// Web UI mode options and entry point (implemented in webui.cpp).
#ifndef IPSAUDIO_WEBUI_HPP
#define IPSAUDIO_WEBUI_HPP

#include <string>

namespace ipsaudio {

struct WebOptions {
    std::string initial_file;  // container to open on start (may be empty)
    std::string browser;       // explicit browser path (--browser / ini browser=)
    std::string profile;       // explicit profile directory (--profile)
    int port = 0;              // 0 = let the OS pick; IPSAUDIO_WEB_PORT overrides
    bool no_browser = false;   // only print/record the URL
    bool webtest = false;      // start the server, self-test the endpoints, exit
    bool launch_only = false;  // start the server, try to open a browser, then exit
    bool gui = false;          // show a message box when the browser cannot start
};

// Starts the local HTTP server and (unless disabled) opens a browser window.
// Returns 0 on success, 1 on failure, 2 when --webtest fails.
int run_web_ui(const WebOptions& opt);

}  // namespace ipsaudio

#endif  // IPSAUDIO_WEBUI_HPP
