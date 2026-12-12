#include "http/http.hh"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include <sandbird.h>
#include <fmt/core.h>

#include "constants/config.hh"

namespace beef::http
{
    namespace
    {
        // Only plain paths that start with one of the cache folders are allowed.
        bool is_safe_cache_path(const char* path)
        {
            const size_t len = strlen(path);

            if (len == 0 || len >= 512 || path[0] != '/')
                return false;

            if (strstr(path, "..") != nullptr || strchr(path, '\\') != nullptr || strchr(path, ':') != nullptr)
                return false;

            return strncmp(path, "/game/", 6) == 0
                || strncmp(path, "/social/", 8) == 0
                || strncmp(path, "/interface/", 11) == 0
                || strncmp(path, "/audio/", 7) == 0;
        }

        void send_text(sb_Event* e, int code, const char* status, const std::string& body)
        {
            sb_send_status(e->stream, code, status);
            sb_send_header(e->stream, "Content-Type", "text/plain");
            sb_send_header(e->stream, "Content-Length", std::to_string(body.size()).c_str());
            sb_write(e->stream, body.data(), body.size());
        }
    }

    int handler(sb_Event* e)
    {
        if (e->type != SB_EV_REQUEST)
            return SB_RES_OK;

        if (strlen(e->path) >= 512)
            return SB_RES_CLOSE;

        fmt::print("{} - {} {}\n", e->address, e->method, e->path);

        // The client asks here which server and port to connect to.
        if (strcmp(e->path, "/growtopia/server_data.php") == 0)
        {
            const std::string body = fmt::format(
                "server|{}\nport|{}\ntype|1\nbeta_server|{}\nbeta_port|{}\nbeta_type|1\nmeta|undefined\nRTENDMARKERBS1001",
                config::address, config::enet::server_port,
                config::address, config::enet::server_port);

            send_text(e, 200, "OK", body);
            return SB_RES_OK;
        }

        // Cache files (game, social, interface, audio) are served from data/cache.
        if (strcmp(e->method, "GET") == 0 && is_safe_cache_path(e->path))
        {
            const std::string path = std::string("data/cache") + e->path;

            std::error_code ec;
            if (!std::filesystem::is_regular_file(path, ec))
            {
                fmt::print("cache file missing: {}\n", path);
                send_text(e, 404, "Not Found", "not found");
                return SB_RES_OK;
            }

            std::ifstream file(path, std::ios::binary);
            if (!file)
            {
                send_text(e, 404, "Not Found", "not found");
                return SB_RES_OK;
            }

            const std::string data((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());

            sb_send_status(e->stream, 200, "OK");
            sb_send_header(e->stream, "Content-Type", "application/octet-stream");
            sb_send_header(e->stream, "Content-Length", std::to_string(data.size()).c_str());
            sb_send_header(e->stream, "Connection", "keep-alive");
            sb_write(e->stream, data.data(), data.size());
            return SB_RES_OK;
        }

        return SB_RES_CLOSE;
    }

    void serve(std::atomic<bool>& running)
    {
        sb_Options opt;
        memset(&opt, 0, sizeof(opt));

        // Accept connections from anywhere (0.0.0.0) for public hosting
        opt.host = "0.0.0.0";
        opt.port = "80";
        opt.handler = handler;

        sb_Server* server = sb_new_server(&opt);

        if (!server)
        {
            fmt::print(stderr, "failed to start http server on port 80 (is another program using it?)\n");
            return;
        }

        fmt::print("http server running at http://{}:{}\n", opt.host, opt.port);

        while (running.load())
        {
            sb_poll_server(server, 1000);
        }

        sb_close_server(server);
    }
}