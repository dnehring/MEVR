---
type: Gotcha
title: The OpenAL Soft source download can stall a release after the builds pass
description: Release packaging can hang on the upstream OpenAL Soft source download even after both renderer builds and ctest finish.
tags: [release, packaging, audio]
status: stable
timestamp: 2026-12-13T14:08:52Z
bitten: [2026-12-13, 2026-12-13, 2026-12-13]
---

# Symptom

The v0.5.4 release timed out in the step named “Build and test the ordinary renderer and optional DLSS renderer.” The log shows both builds finished and all 123 tests passed. The last line before cancellation was the first attempt to download `openal-soft-1.25.2.tar.bz2` from `openal-soft.org`. It sat there for about four hours and twenty minutes. The same upstream download had also stalled in a fork's run, as recorded in commit `5decadf1`.

The v0.5.5 release also passed all 123 tests. It then sat for 29 minutes after logging the first attempt against the GitHub mirror, until that run was cancelled. The last line identifies the OpenAL packaging stage. The log ends before confirming the download, checksum, extraction or library build.

# Cause

`package-release.ps1` fetches and builds OpenAL Soft when the DLL is absent. The tagged script passed `-TimeoutSec 60` to `Invoke-WebRequest`, but the hosted run never left its first attempt to try the mirror.

# Check

Read the tail of the package job log. A completed renderer build and ctest summary followed by a lone `openal-soft.org` URL identifies the download stage.

# Fix in place

`fetch-openal-soft.ps1` tries the MEVR mirror first in GitHub Actions. Each curl attempt has a 15-second connection timeout and a 60-second total deadline. The fetched source must match the pinned SHA-256 before the build starts. An existing tarball can also be supplied with `-Tarball`. The v0.5.5 run exceeded the expected time despite those settings. To diagnose another hosted attempt, log completion of the transfer, checksum and extraction separately before building the DLL.

# Citations

- [v0.5.4 package job](https://github.com/dnehring/MEVR/actions/runs/49086438418/job/150992842997)
- [v0.5.5 package job](https://github.com/dnehring/MEVR/actions/runs/49120231525/job/151099625884)
- [OpenAL Soft fetch script](../../../tools/fetch-openal-soft.ps1)
