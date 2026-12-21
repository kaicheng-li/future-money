#include "runtime_bridge.h"
#include <pybind11/pybind11.h>
#include <stdexcept>
namespace py=pybind11;
namespace runtime {
// Engine computation releases the GIL; acquire it only for Python I/O/library calls.
std::string http_request(const std::string& url,const std::string& body){
    py::gil_scoped_acquire gil;
    try{return py::module_::import("workbench_runtime").attr("http_request")(url,body).cast<std::string>();}
    catch(const py::error_already_set& e){throw std::runtime_error(e.what());}
}
std::string data_directory(){
    py::gil_scoped_acquire gil;
    return py::str(py::module_::import("workbench_runtime").attr("DATA"));
}
std::string sha256(const std::string& value){
    py::gil_scoped_acquire gil;
    return py::module_::import("hashlib").attr("sha256")(py::bytes(value)).attr("hexdigest")().cast<std::string>();
}
std::string report_nonce(){
    py::gil_scoped_acquire gil;
    return py::module_::import("secrets").attr("token_hex")(8).cast<std::string>();
}
}
