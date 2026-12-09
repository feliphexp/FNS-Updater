#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

#include <switch.h>

namespace {
    std::string readKey(const std::string& path, const std::string& key)
    {
        std::ifstream file(path);
        std::string line;
        std::string prefix = key + "=";
        while (std::getline(file, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.rfind(prefix, 0) == 0) {
                return line.substr(prefix.size());
            }
        }
        return "";
    }

    bool copyFileRaw(const std::string& from, const std::string& to)
    {
        std::ifstream src(from, std::ios::binary);
        std::ofstream dst(to, std::ios::binary | std::ios::trunc);
        if (!src.good() || !dst.good()) return false;
        dst << src.rdbuf();
        dst.flush();
        return dst.good();
    }
}  // namespace

int main(int argc, char* argv[])
{
    const std::string confPath = "/config/fns-updater/update.conf";
    std::string src = readKey(confPath, "SRC");
    std::string dst = readKey(confPath, "DST");

    if (dst.empty()) {
        dst = "/switch/FNS-Updater/FNS-Updater.nro";
    }

    std::error_code ec;
    if (!src.empty() && std::filesystem::exists(src, ec)) {
        auto sz = std::filesystem::file_size(src, ec);
        if (!ec && sz > 500000) {
            // FNS-Updater ja foi encerrado: zero lock no arquivo de destino!
            std::remove(dst.c_str());
            if (std::rename(src.c_str(), dst.c_str()) != 0) {
                if (copyFileRaw(src, dst)) {
                    std::remove(src.c_str());
                }
            }
        }
    }

    std::remove(confPath.c_str());
    std::remove("/config/fns-updater/app-forwarder.nro");

    std::string sdmcDst = (dst.rfind("sdmc:", 0) == 0) ? dst : ("sdmc:" + dst);
    std::string arg = "\"" + sdmcDst + "\"";
    envSetNextLoad(sdmcDst.c_str(), arg.c_str());
    return 0;
}
