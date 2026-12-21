"""
PlatformIO pre-build script: inject git branch and short SHA into
CROSSPOINT_VERSION for development environments.

Results in a version string like:  1.1.0-dev-feat-kosync-xpath-05c6cf8
Release environments are unaffected; they set CROSSPOINT_VERSION in the ini.
"""

import configparser
import datetime
import os
import subprocess
import sys


def warn(msg):
    print(f"WARNING [git_branch.py]: {msg}", file=sys.stderr)


def run_git_value(project_dir, args, label):
    try:
        value = subprocess.check_output(
            ["git", *args], text=True, stderr=subprocess.PIPE, cwd=project_dir
        ).strip()
        # Strip characters that would break a C string literal
        return "".join(c for c in value if c not in '"\\')
    except FileNotFoundError:
        warn(f'git not found on PATH; {label} suffix will be "unknown"')
        return "unknown"
    except subprocess.CalledProcessError as e:
        warn(
            f"git command failed (exit {e.returncode}): "
            f'{e.stderr.strip()}; {label} suffix will be "unknown"'
        )
        return "unknown"
    except OSError as e:
        warn(f'OS error reading git {label}: {e}; {label} suffix will be "unknown"')
        return "unknown"
    except Exception as e:  # pylint: disable=broad-exception-caught
        warn(
            f"Unexpected error reading git {label}: {e}; "
            f'{label} suffix will be "unknown"'
        )
        return "unknown"


def get_git_branch(project_dir):
    branch = run_git_value(project_dir, ["rev-parse", "--abbrev-ref", "HEAD"], "branch")
    # Detached HEAD has no branch name.
    if branch == "HEAD":
        return "detached"
    return branch


def get_git_short_sha(project_dir):
    return run_git_value(project_dir, ["rev-parse", "--short", "HEAD"], "short SHA")


def get_base_version(project_dir):
    ini_path = os.path.join(project_dir, "platformio.ini")
    if not os.path.isfile(ini_path):
        warn(f'platformio.ini not found at {ini_path}; base version will be "0.0.0"')
        return "0.0.0"
    config = configparser.ConfigParser()
    config.read(ini_path, encoding="utf-8")
    if not config.has_option("crosspoint", "version"):
        warn('No [crosspoint] version in platformio.ini; base version will be "0.0.0"')
        return "0.0.0"
    return config.get("crosspoint", "version")


def get_git_full_sha(project_dir):
    return run_git_value(project_dir, ["rev-parse", "HEAD"], "full SHA")


def get_build_date():
    # UTC ISO-8601, the same shape the release manifest's built_at uses, so
    # the dual-boot update screen can compare the two as strings. The env
    # override keeps reproducible-build setups in control of the stamp.
    override = os.environ.get("CROSSPLAY_BUILD_DATE", "").strip()
    if override:
        return "".join(c for c in override if c not in '"\\')
    return datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")


def inject_version(env):
    project_dir = env["PROJECT_DIR"]

    # Dual-boot OTA: every env embeds the full commit and build date, but
    # only into translation units that name the macros (today just
    # src/network/DualBootUpdate.cpp), so the rest of the tree stays cached
    # across commits and the date stamp rebuilds one file, not the world.
    full_sha = get_git_full_sha(project_dir)
    build_date = get_build_date()

    # The version string itself only applies to development environments;
    # release envs set it via build_flags in platformio.ini and are
    # unaffected. FORK CHANGE: upstream lists 'sticky' here too; this fork's
    # [env:sticky] defines CROSSPOINT_VERSION in the ini like [env:x4pro],
    # and a second definition from here is fatal in the ESP-IDF component
    # builds (-Werror on the redefinition; see the x4pro_common comment in
    # platformio.ini).
    version_string = None
    if env["PIOENV"] in ("default",):
        base_version = get_base_version(project_dir)
        branch = get_git_branch(project_dir)
        short_sha = get_git_short_sha(project_dir)
        version_string = f"{base_version}-dev-{branch}-{short_sha}"

    def add_version(build_env, node):
        contents = node.srcnode().get_contents()
        defines = []
        if version_string is not None and b"CROSSPOINT_VERSION" in contents:
            defines.append(("CROSSPOINT_VERSION", f'\\"{version_string}\\"'))
        if b"CROSSPLAY_BUILD_COMMIT" in contents:
            defines.append(("CROSSPLAY_BUILD_COMMIT", f'\\"{full_sha}\\"'))
        if b"CROSSPLAY_BUILD_DATE" in contents:
            defines.append(("CROSSPLAY_BUILD_DATE", f'\\"{build_date}\\"'))
        if not defines:
            return node
        version_env = build_env.Clone()
        version_env.Append(CPPDEFINES=defines)
        return version_env.Object(node)

    env.AddBuildMiddleware(add_version)
    if version_string is not None:
        print(f"CrossPlay build version: {version_string}")
    print(f"CrossPlay build commit: {full_sha} date: {build_date}")


# PlatformIO/SCons entry point — Import and env are SCons builtins injected at runtime.
# When run directly with Python (e.g. for validation), a lightweight fake env is used
# so the git/version logic can be exercised without a full build.
try:
    Import("env")  # noqa: F821  # type: ignore[name-defined]
    inject_version(env)  # noqa: F821  # type: ignore[name-defined]
except NameError:

    class _Env(dict):
        def AddBuildMiddleware(self, _):
            # Validation mode only reports the computed version.
            return None

    _project_dir = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    inject_version(_Env({"PIOENV": "default", "PROJECT_DIR": _project_dir}))
