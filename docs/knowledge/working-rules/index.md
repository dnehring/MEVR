# How work is done on this project

* [Game runs on the shared machine](game-runs.md) - The run lock and its caps, holding it only for the capture, stopping when it is refused, backing up and restoring the player's saves, scripted runs and route checks, sampled runs, attributing failures, the GPU and model training.
* [Evidence first, and the owner's time](evidence-and-owner-time.md) - Same-pose measurements, snapshots and an image oracle for visual bugs, the tracked-headset stereo acceptance gate, one verdict request per headset show, the build before the tests, process suggestions only for shared bottlenecks.
* [Builds, deploys and the shared checkout](builds-deploys-and-the-checkout.md) - Host and mod from one commit (HostServices), one owner for the installed build, play builds with tools/play-latest.ps1, staging and history in the shared main checkout, data a tool reads again never in scratch/, pruning landed worktrees, fast lanes.
* [Writing research and knowledge](writing-research-and-knowledge.md) - Recurring problems into the gotchas bundle, research logs as implementation guides, and where each other kind of documentation goes.
