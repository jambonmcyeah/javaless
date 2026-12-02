#!/system/bin/sh
# Android's debug wrapper receives the original app_process command. Preserve
# it for WrapperInit PID-pipe and process-start-sequence parsing in native main.
exec "${0%/*}/libnative_app.so" --wrapped "$@"
