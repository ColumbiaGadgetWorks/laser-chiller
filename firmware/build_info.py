# Adds the version and update-site address to the build.
# GitHub Actions sets both; a build on your own PC is marked "-dev".
import os

Import("env")  # noqa: F821 (provided by PlatformIO)

version = os.environ.get("FW_VERSION", "1.0.0-dev")
update_url = os.environ.get("UPDATE_URL", "")
env.Append(CPPDEFINES=[  # noqa: F821
    ("FW_VERSION", env.StringifyMacro(version)),  # noqa: F821
    ("UPDATE_URL", env.StringifyMacro(update_url)),  # noqa: F821
])
