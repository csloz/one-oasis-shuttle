#include "shuttle_config.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "argtable3/argtable3.h"
#include "esp_console.h"
#include "esp_log.h"
#include "esp_system.h"
#include "nvs.h"

namespace {

constexpr const char* kTag = "shuttle.cfg";
constexpr const char* kNamespace = "shuttle";

ShuttleConfig* g_config = nullptr;
ShuttleConsoleHooks g_hooks;

void GetStr(nvs_handle_t handle, const char* key, char* out, size_t cap) {
    size_t length = cap;
    if (nvs_get_str(handle, key, out, &length) != ESP_OK) {
        out[0] = '\0';
    }
}

void Copy(char* out, size_t cap, const char* src) {
    std::snprintf(out, cap, "%s", src);
}

int ClampRefresh(int minutes) {
    return std::clamp(minutes, 1, 120);
}

int ClampTz(int hours) {
    return std::clamp(hours, -12, 14);
}

struct {
    struct arg_str* key;
    struct arg_str* value;
    struct arg_end* end;
} g_set_args;

int CmdShow(int, char**) {
    const ShuttleConfig& c = *g_config;
    printf("ssid     %s\n", c.ssid);
    printf("pass     %s\n", c.password[0] ? "(set)" : "(empty)");
    printf("refresh  %d min\n", c.refresh_min);
    printf("url      %s\n", c.schedule_url[0] ? c.schedule_url : "(none)");
    printf("tz       UTC%+d\n", c.tz_offset_h);
    printf("flip     %s\n", c.flip ? "on" : "off");
    printf("ap       %s\n", c.ap_force ? "force on boot" : "auto (no creds)");
    printf("auto-upd %s\n", c.auto_update ? "on" : "off");
    return 0;
}

int CmdSet(int argc, char** argv) {
    const int errors = arg_parse(argc, argv, (void**)&g_set_args);
    if (errors != 0) {
        arg_print_errors(stderr, g_set_args.end, argv[0]);
        return 1;
    }
    const char* key = g_set_args.key->sval[0];
    const char* value =
        g_set_args.value->count ? g_set_args.value->sval[0] : "";
    ShuttleConfig& c = *g_config;
    if (strcmp(key, "ssid") == 0) {
        Copy(c.ssid, sizeof(c.ssid), value);
    } else if (strcmp(key, "pass") == 0) {
        Copy(c.password, sizeof(c.password), value);
    } else if (strcmp(key, "refresh") == 0) {
        c.refresh_min = ClampRefresh(atoi(value));
    } else if (strcmp(key, "url") == 0) {
        Copy(c.schedule_url, sizeof(c.schedule_url), value);
    } else if (strcmp(key, "tz") == 0) {
        c.tz_offset_h = ClampTz(atoi(value));
    } else if (strcmp(key, "flip") == 0) {
        c.flip = (strcmp(value, "on") == 0 || strcmp(value, "1") == 0) ? 1 : 0;
    } else if (strcmp(key, "ap") == 0) {
        c.ap_force =
            (strcmp(value, "on") == 0 || strcmp(value, "1") == 0) ? 1 : 0;
    } else if (strcmp(key, "autoup") == 0) {
        c.auto_update =
            (strcmp(value, "on") == 0 || strcmp(value, "1") == 0) ? 1 : 0;
    } else {
        printf("unknown key '%s' (ssid pass refresh url tz flip ap autoup)\n",
               key);
        return 1;
    }
    printf("set %s; run 'shuttle-save' then 'shuttle-reboot'\n", key);
    return 0;
}

int CmdSave(int, char**) {
    const esp_err_t err = ShuttleConfigSave(*g_config);
    printf("%s\n", err == ESP_OK ? "saved" : esp_err_to_name(err));
    return err == ESP_OK ? 0 : 1;
}

int CmdRefresh(int, char**) {
    if (g_hooks.refresh_now) {
        g_hooks.refresh_now();
        printf("refresh triggered\n");
    }
    return 0;
}

int CmdReboot(int, char**) {
    printf("rebooting\n");
    fflush(stdout);
    esp_restart();
    return 0;
}

}  // namespace

esp_err_t ShuttleConfigLoad(ShuttleConfig* out) {
    if (out == nullptr) {
        return ESP_ERR_INVALID_ARG;
    }
    // Per-field NVS: a missing key keeps the struct default, so new fields
    // reach already-provisioned boards without migration.
    nvs_handle_t handle;
    if (nvs_open(kNamespace, NVS_READONLY, &handle) != ESP_OK) {
        return ESP_OK;
    }
    char scratch[192];
    GetStr(handle, "ssid", scratch, sizeof(scratch));
    if (scratch[0]) Copy(out->ssid, sizeof(out->ssid), scratch);
    GetStr(handle, "pass", scratch, sizeof(scratch));
    if (scratch[0]) Copy(out->password, sizeof(out->password), scratch);
    GetStr(handle, "url", scratch, sizeof(scratch));
    if (scratch[0]) Copy(out->schedule_url, sizeof(out->schedule_url), scratch);
    uint16_t refresh = 0;
    if (nvs_get_u16(handle, "refresh", &refresh) == ESP_OK && refresh > 0) {
        out->refresh_min = ClampRefresh(refresh);
    }
    int8_t tzh = 0;
    if (nvs_get_i8(handle, "tzh", &tzh) == ESP_OK) {
        out->tz_offset_h = ClampTz(tzh);
    }
    uint8_t flip = 0;
    if (nvs_get_u8(handle, "flip", &flip) == ESP_OK) {
        out->flip = flip ? 1 : 0;
    }
    uint8_t ap = 0;
    if (nvs_get_u8(handle, "ap", &ap) == ESP_OK) {
        out->ap_force = ap ? 1 : 0;
    }
    uint8_t autoup = 0;
    if (nvs_get_u8(handle, "autoup", &autoup) == ESP_OK) {
        out->auto_update = autoup ? 1 : 0;
    }
    nvs_close(handle);
    return ESP_OK;
}

esp_err_t ShuttleConfigSave(const ShuttleConfig& config) {
    nvs_handle_t handle;
    esp_err_t err = nvs_open(kNamespace, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        return err;
    }
    nvs_set_str(handle, "ssid", config.ssid);
    nvs_set_str(handle, "pass", config.password);
    nvs_set_str(handle, "url", config.schedule_url);
    nvs_set_u16(handle, "refresh",
                static_cast<uint16_t>(ClampRefresh(config.refresh_min)));
    nvs_set_i8(handle, "tzh",
               static_cast<int8_t>(ClampTz(config.tz_offset_h)));
    nvs_set_u8(handle, "flip", config.flip ? 1 : 0);
    nvs_set_u8(handle, "ap", config.ap_force ? 1 : 0);
    nvs_set_u8(handle, "autoup", config.auto_update ? 1 : 0);
    err = nvs_commit(handle);
    nvs_close(handle);
    return err;
}

bool ShuttleConfigComplete(const ShuttleConfig& config) {
    return config.ssid[0] != '\0';
}

void ShuttleConfigRegisterConsole(ShuttleConfig* config,
                                  ShuttleConsoleHooks hooks) {
    g_config = config;
    g_hooks = hooks;
    esp_console_repl_t* repl = nullptr;
    esp_console_repl_config_t repl_config = ESP_CONSOLE_REPL_CONFIG_DEFAULT();
    repl_config.prompt = "shuttle>";
    repl_config.max_cmdline_length = 200;
    if (esp_console_new_repl_stdio(&repl_config, &repl) != ESP_OK) {
        ESP_LOGW(kTag, "console unavailable; using stored config only");
        return;
    }
    g_set_args.key = arg_str1(nullptr, nullptr, "<key>",
                              "ssid|pass|refresh|url|tz|flip|ap|autoup");
    g_set_args.value = arg_str0(nullptr, nullptr, "<value>", "new value");
    g_set_args.end = arg_end(2);

    const esp_console_cmd_t commands[] = {
        {"shuttle-show", "Print configuration", nullptr, CmdShow, nullptr,
         nullptr, nullptr},
        {"shuttle-set", "Set a config key", nullptr, CmdSet, &g_set_args,
         nullptr, nullptr},
        {"shuttle-save", "Write config to NVS", nullptr, CmdSave, nullptr,
         nullptr, nullptr},
        {"shuttle-now", "Refresh the display immediately", nullptr, CmdRefresh,
         nullptr, nullptr, nullptr},
        {"shuttle-reboot", "Restart", nullptr, CmdReboot, nullptr, nullptr,
         nullptr},
    };
    for (const auto& command : commands) {
        ESP_ERROR_CHECK(esp_console_cmd_register(&command));
    }
    ESP_ERROR_CHECK(esp_console_start_repl(repl));
    ESP_LOGI(kTag, "console ready: shuttle-set / shuttle-save / shuttle-now");
}
