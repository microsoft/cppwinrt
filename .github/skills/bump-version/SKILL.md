---
name: bump-version
description: Bump the C++/WinRT release major/minor version and keep OneBranch build names consistent. Use for requests to change the release version, not dependency versions.
---

# Bump the release version

1. Determine the requested major/minor version. If it is ambiguous, ask before
   editing. Inspect the worktree and use a separate worktree when needed to avoid
   disturbing concurrent work.
2. Read these files and update only the release major/minor values:
   - `.pipelines/variables/version.yml`: `MajorVersion` and `MinorVersion`.
   - `.pipelines/OneBranch.Official.yml`: the `name` prefix, `MAJOR.MINOR`.
   - `.pipelines/OneBranch.PullRequest.yml`: the `name` prefix,
     `PullRequest_MAJOR.MINOR`.
3. Preserve the date/revision suffixes, counter, `BuildVersion`, `PatchVersion`,
   and official/unofficial NuGet version expressions. Do not reset counters or
   change the versioning scheme.
4. Search for other release-version sources before concluding. Trace
   `CppWinRTBuildVersion` / `CPPWINRT_VERSION_STRING` through the build and
   `prebuild/main.cpp`; binary resource versions already derive from the supplied
   version. Keep dummy versions such as `999.999.999.999`, historical examples,
   dependency versions, and unrelated numeric literals unchanged.
5. Run the consistency check below from the repository root, supplying the
   requested version, and run `git diff --check`. Inspect the final diff for
   unrelated changes. YAML-only version bumps do not require a C++ rebuild;
   distinguish local consistency checks from an actual OneBranch build.

```sh
python3 - 3.1 <<'PY'
from pathlib import Path
import re
import sys

requested = sys.argv[1]
assert re.fullmatch(r"[0-9]+\.[0-9]+", requested), requested
root = Path(".pipelines")
variables = (root / "variables/version.yml").read_text()
major = re.findall(r'^  MajorVersion: "([0-9]+)"$', variables, re.M)
minor = re.findall(r'^  MinorVersion: "([0-9]+)"$', variables, re.M)
assert len(major) == len(minor) == 1, "Missing or duplicate version variables"
assert f"{major[0]}.{minor[0]}" == requested, "Release version mismatch"
for filename, prefix in (
    ("OneBranch.Official.yml", ""),
    ("OneBranch.PullRequest.yml", "PullRequest_"),
):
    names = re.findall(r"^name: (.+)$", (root / filename).read_text(), re.M)
    expected = f"{prefix}{requested}.$(date:yyMMdd)$(rev:.r)"
    assert names == [expected], f"{filename}: expected {expected}, got {names}"
print(f"Release variables and both pipeline names agree on {requested}")
PY
git diff --check
```

The earlier 3.0 bump, <https://github.com/microsoft/cppwinrt/pull/1547>,
also refactored dummy versions and resource generation. Those changes are
already present and are not part of a routine version bump.
