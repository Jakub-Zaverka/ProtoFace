"""Fix stale STA status in the ESP32 Arduino Wi-Fi library for this build."""

from pathlib import Path

Import("env")

framework = Path(env.PioPlatform().get_package_dir("framework-arduinoespressif32"))
wifi_source = (framework / "libraries/WiFi/src/WiFiGeneric.cpp").resolve()
stale_status = "        } else if(reason == WIFI_REASON_AUTH_EXPIRE) {\n\n"
fixed_status = (
    "        } else if(reason == WIFI_REASON_AUTH_EXPIRE) {\n"
    "            WiFiSTAClass::_setStatus(WL_CONNECTION_LOST);\n"
)


def patch_wifi_source(build_env, node):
    source = Path(node.srcnode().get_abspath()).resolve()
    if source != wifi_source:
        return node

    original = source.read_text(encoding="utf-8")
    if fixed_status in original:
        return node
    if original.count(stale_status) != 1:
        raise RuntimeError("Review the AUTH_EXPIRE Wi-Fi patch for this Arduino core")

    patched = Path(build_env.subst("$BUILD_DIR")) / "wifi_patch" / source.name
    patched.parent.mkdir(parents=True, exist_ok=True)
    content = original.replace(stale_status, fixed_status, 1)
    if not patched.is_file() or patched.read_text(encoding="utf-8") != content:
        patched.write_text(content, encoding="utf-8")
    return build_env.File(str(patched))


env.AddBuildMiddleware(patch_wifi_source, "*WiFiGeneric.cpp")
