// See crash_report.h. Part of this fork (2026-12-17), not Zion's.
#include "crash_report.h"
#include "config.h"
#include "diag_log.h"

#include <Arduino.h>
#include <WebServer.h>
#include <ArduinoJson.h>
#include "esp_app_desc.h"
#include "esp_partition.h"
#include "sdkconfig.h"

// The Arduino core's prebuilt ESP-IDF (pioarduino 53.03.13, IDF 5.3) saves crashes to flash
// in ELF format; checked in its esp32s3 sdkconfig.h on 2026-12-17. If a later core drops
// that, /crash says "supported": false instead of failing to build.
#if CONFIG_ESP_COREDUMP_ENABLE_TO_FLASH && CONFIG_ESP_COREDUMP_DATA_FORMAT_ELF
#include "esp_core_dump.h"
#define ORB_HAVE_COREDUMP 1
#else
#define ORB_HAVE_COREDUMP 0
#endif

namespace crash_report {
namespace {

bool s_saved = false;

String hex32(uint32_t v) {
    char b[12];
    snprintf(b, sizeof(b), "0x%08lx", (unsigned long)v);
    return String(b);
}

String running_elf() {
    char b[17] = {0};
    esp_app_get_elf_sha256(b, sizeof(b));
    return String(b);
}

// What an Xtensa exception number means, in words (the common ones).
const char *cause_text(uint32_t c) {
    switch (c) {
        case 0:  return "illegal instruction";
        case 2:  return "instruction fetch error";
        case 3:  return "load/store error";
        case 6:  return "divide by zero";
        case 9:  return "unaligned load or store";
        case 20: return "instruction fetch from a forbidden address";
        case 28: return "read from a bad address (often a null pointer)";
        case 29: return "write to a bad address (often a null pointer)";
        default: return "";
    }
}

#if ORB_HAVE_COREDUMP
// IDF 5.3 answers ESP_ERR_INVALID_SIZE both for an empty (erased or never used) crash area
// and for a cut-off dump, so look at the dump's length word ourselves first: all ones means
// nothing is saved. Found on 2026-12-17: after /crash/clear the Orb said "damaged", and an
// Orb that had never crashed would have said a crash was saved.
esp_err_t check_image() {
    const esp_partition_t *p = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_COREDUMP, nullptr);
    if (!p) return ESP_ERR_NOT_FOUND;
    uint32_t len = 0;
    if (esp_partition_read(p, 0, &len, sizeof(len)) == ESP_OK && len == 0xFFFFFFFFu) return ESP_ERR_NOT_FOUND;
    return esp_core_dump_image_check();
}

#endif

void fill(JsonDocument &d) {
    d["running_version"] = FW_VERSION;
    d["running_elf"] = running_elf();
#if !ORB_HAVE_COREDUMP
    d["supported"] = false;
    d["saved"] = false;
#else
    d["supported"] = true;
    const esp_err_t chk = check_image();
    if (chk == ESP_ERR_NOT_FOUND) { d["saved"] = false; return; }
    if (chk != ESP_OK) {          // something was written but is not readable (too big? cut off?)
        d["saved"] = true;
        d["damaged"] = esp_err_to_name(chk);
        return;
    }
    d["saved"] = true;
    // Small (about 200 bytes), so ordinary internal memory; read straight from flash.
    esp_core_dump_summary_t *s = (esp_core_dump_summary_t *)calloc(1, sizeof(esp_core_dump_summary_t));
    if (!s) { d["error"] = "no memory to read it"; return; }
    if (esp_core_dump_get_summary(s) == ESP_OK) {
        char task[sizeof(s->exc_task) + 1] = {0};
        memcpy(task, s->exc_task, sizeof(s->exc_task));
        char elf[APP_ELF_SHA256_SZ + 1] = {0};
        memcpy(elf, s->app_elf_sha256, APP_ELF_SHA256_SZ);
        d["task"] = task;
        d["pc"] = hex32(s->exc_pc);
        JsonArray bt = d["backtrace"].to<JsonArray>();
        for (uint32_t i = 0; i < s->exc_bt_info.depth && i < 16; ++i) bt.add(hex32(s->exc_bt_info.bt[i]));
        d["backtrace_damaged"] = s->exc_bt_info.corrupted;
        d["cause"] = s->ex_info.exc_cause;
        d["cause_text"] = cause_text(s->ex_info.exc_cause);
        d["address"] = hex32(s->ex_info.exc_vaddr);
        d["elf"] = elf;
        d["same_build"] = running_elf().startsWith(elf) && elf[0];
    } else {
        d["error"] = "summary unreadable";
    }
    free(s);
    char reason[200] = {0};
    if (esp_core_dump_get_panic_reason(reason, sizeof(reason)) == ESP_OK) d["reason"] = reason;
#endif
}

}  // namespace

void boot() {
#if ORB_HAVE_COREDUMP
    s_saved = check_image() != ESP_ERR_NOT_FOUND;
#endif
    Serial.printf("[crash] %s\n", s_saved ? "a crash is saved: theorb.local/crash" : "no crash saved");
    if (s_saved) diag::log("crash saved (theorb.local/crash)");
}

bool saved() { return s_saved; }

void register_web(WebServer &web) {
    web.on("/crash", HTTP_GET, [&web]() {
        JsonDocument d;
        fill(d);
        String out;
        serializeJsonPretty(d, out);
        web.send(200, "application/json", out);
    });
    web.on("/crash/clear", HTTP_POST, [&web]() {
#if ORB_HAVE_COREDUMP
        const esp_err_t e = esp_core_dump_image_erase();
        if (e == ESP_OK) s_saved = false;
        web.send(e == ESP_OK ? 200 : 500, "application/json",
                 e == ESP_OK ? "{\"ok\":true}" : String("{\"ok\":false,\"error\":\"") + esp_err_to_name(e) + "\"}");
#else
        web.send(200, "application/json", "{\"ok\":true,\"supported\":false}");
#endif
    });
}

}  // namespace crash_report
