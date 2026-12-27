#!/system/bin/sh
[ "$ARCH" = arm64 ] || abort "Sony HEIF Entry requires ARM64."
[ "$API" -eq 36 ] || abort "This prototype targets Android 16 (API 36)."
if [ "$ZYGISK_ENABLED" != 1 ] && [ ! -d /data/adb/modules/zygisksu ]; then
  abort "Enable Magisk Zygisk, or install and activate Zygisk Next for KernelSU."
fi
set_perm_recursive "$MODPATH" 0 0 0755 0644

CONFIG_DIR="/data/adb/sony_heif_entry"
CONFIG_FILE="$CONFIG_DIR/targets.txt"
mkdir -p "$CONFIG_DIR"
chmod 0755 "$CONFIG_DIR"
if [ ! -f "$CONFIG_FILE" ]; then
  cat <<'EOF' > "$CONFIG_FILE"
# Sony HEIF Entry target process allowlist
# One process name per line; lines starting with # are comments.
# Exact match:  com.tencent.mobileqq
# Prefix match: com.tencent.mobileqq* (matches main + :subprocesses)
# Subprocess:   com.tencent.mobileqq:* (matches :subprocesses only)
# Changes take effect after force-stopping and reopening the target app.
# Deleting this file restores the built-in default allowlist.

com.miui.gallery
com.tencent.mm
jp.co.sony.ips.portalapp
com.tencent.mobileqq
com.xingin.xhs
com.android.fileexplorer
EOF
  chmod 0644 "$CONFIG_FILE"
  ui_print "Created default target list: $CONFIG_FILE"
else
  ui_print "Preserved existing target list: $CONFIG_FILE"
fi

ui_print "Sony HEIF Entry: process hooks only; no system mount or system file writes."
ui_print "Edit $CONFIG_FILE to add or remove target apps without rebuilding."
ui_print "Activation needs a framework/zygote reload; no reboot is performed by this module."
