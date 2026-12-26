"""PlatformIO pre-script: name the slot-1 app image marauder.bin.

Only the marauder-app environment is affected; every other env (including the
reader) keeps the default firmware.bin. This makes the artifact you copy to the
SD card read as marauder.bin instead of firmware.bin.
"""

Import("env")  # noqa: F821  # SCons builtin

if env["PIOENV"] == "marauder-app":  # noqa: F821
    env.Replace(PROGNAME="marauder")  # noqa: F821
    print("App output name: marauder.bin")
