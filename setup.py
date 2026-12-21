from setuptools import setup
from pybind11.setup_helpers import Pybind11Extension, build_ext

setup(
    name="strategy-checkup-engine",
    version="1.1.0",
    packages=[],
    ext_modules=[Pybind11Extension(
        "_checkup",
        ["src/web/native.cpp", "src/web/runtime_bridge.cpp", "src/core/checkup.cpp",
         "src/data.cpp", "src/json.cpp", "src/checkup_report.cpp"],
        include_dirs=["src"],
        cxx_std=17,
    )],
    cmdclass={"build_ext": build_ext},
)
