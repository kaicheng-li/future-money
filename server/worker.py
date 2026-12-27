"""Independent compute processes consuming the shared SQLite task queue."""
import argparse
import json
import logging
import multiprocessing
import os
import secrets
import signal
import threading
import time


def heartbeat(stop, jid, owner):
    import db
    import tasks
    try:
        while not stop.wait(10):
            try:
                if not tasks.renew(jid, owner):
                    return
            except Exception:
                logging.exception("Task heartbeat failed: %s", jid)
    finally:
        db.close()


class StopState:
    def __init__(self):
        self.requested = False
        self.force = False
        self.count = 0

    def handle(self, *_):
        # Signal handlers only set flags; no locks, Event.set() or IPC here.
        if self.requested:
            self.force = True
            self.count += 1
            if self.count >= 2:   # 第 3 次 Ctrl+C:无论卡在哪里都立即退出(任务已持久化,租约会自行过期)
                os.write(2, "强制退出\n".encode())
                os._exit(130)
        else:
            os.write(2, "正在停止计算进程,再按 Ctrl+C 强制结束…\n".encode())
        self.requested = True


def install_signals(state):
    signal.signal(signal.SIGINT, state.handle)
    signal.signal(signal.SIGTERM, state.handle)


def consume(owner_token):
    import cache
    import db
    import v1
    import tasks
    import workbench

    state = StopState()
    install_signals(state)
    db.init()
    v1.init()
    tasks.init()
    workbench.native()
    owner = f"{os.getpid()}-{owner_token}"
    try:
        while not state.requested:
            record = tasks.claim(owner)
            if not record:
                cache.wait_for_work(timeout=1.0)
                continue
            heartbeat_stop = threading.Event()
            thread = threading.Thread(target=heartbeat, args=(heartbeat_stop, record["id"], owner), daemon=True)
            thread.start()
            try:
                workbench.run_job(record["id"], record["user_id"], json.loads(record["params"]), owner)
            finally:
                heartbeat_stop.set()
                thread.join(timeout=1)
    finally:
        db.close()


def release_workers(owners):
    import db
    import tasks
    try:
        tasks.release_owners(owners)
    except Exception:
        logging.exception("Could not release worker leases; they will expire normally")
    finally:
        db.close()


def stop_children(children, state):
    print("Stopping compute processes...", flush=True)
    for process, _ in children:
        if process.is_alive():
            process.terminate()
    deadline = time.monotonic() + 3
    while not state.force and time.monotonic() < deadline and any(p.is_alive() for p, _ in children):
        for process, _ in children:
            process.join(timeout=.05)
    for process, _ in children:
        if process.is_alive():
            process.kill()
    for process, _ in children:
        process.join(timeout=1)
    # Release only leases of children confirmed dead, never a live worker's lease.
    release_workers([owner for process, owner in children if not process.is_alive()])
    print("Compute processes stopped; unfinished tasks remain saved.", flush=True)


def available_cpus():
    return len(os.sched_getaffinity(0)) if hasattr(os, "sched_getaffinity") else (os.cpu_count() or 1)


def main():
    parser = argparse.ArgumentParser(description="Run independent calculation workers")
    parser.add_argument("--processes", type=int, default=int(os.getenv("COMPUTE_WORKERS", "0")), help="0 uses available CPU cores")
    args = parser.parse_args()
    if args.processes < 0:
        parser.error("processes must be non-negative")
    count = args.processes or available_cpus()
    context = multiprocessing.get_context("spawn")
    state = StopState()
    install_signals(state)
    import db
    import v1
    import tasks
    import workbench
    db.init()
    v1.init()
    tasks.init()
    workbench.native()
    db.close()
    children = []

    def launch():
        owner_token = secrets.token_hex(8)
        process = context.Process(target=consume, args=(owner_token,))
        process.start()
        return process, f"{process.pid}-{owner_token}"

    print(f"Starting {count} compute processes; supervisor PID={os.getpid()}; tasks are persisted in SQLite", flush=True)
    try:
        for _ in range(count):
            if state.requested:
                break
            children.append(launch())
        while not state.requested:
            time.sleep(.1)
            if state.requested:
                break
            for index, (process, owner) in enumerate(children):
                if not process.is_alive():
                    process.join(timeout=0)
                    release_workers([owner])
                    children[index] = launch()
    finally:
        stop_children(children, state)


if __name__ == "__main__":
    main()
