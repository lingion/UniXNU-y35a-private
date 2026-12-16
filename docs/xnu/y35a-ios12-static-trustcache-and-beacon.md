# Y35A iOS 12 (16G102) static TrustCache merge and launchd beacon

## merge_static_trustcache.py

`scripts/y35a/merge_static_trustcache.py` reads one or more iOS 12 v1 TrustCaches (raw or IM4P `trst`), merges them into a single sorted, deduplicated `trust_cache_module1`, and optionally wraps it as `serialized_trust_caches` (`num_caches=1`, one offset) as consumed by `osfmk/arm64/y35a_trustcache.c`.

The real 16G102 System cache `048-78033-095.dmg.trustcache` is sorted but carries duplicate cdhashes (1737 entries, 1732 unique), so the kernel loader rejects it unmerged; the merge step is required.

```
python3 scripts/y35a/merge_static_trustcache.py 048-78033-095.dmg.trustcache restore-trustcache.bin \
  --out-module static.bin --out-serialized static-serialized.bin --report report.json
```

Inputs are only read; existing outputs are refused; conflicting metadata for one cdhash is a hard error.

## diagnostic_launchd_beacon.py

`scripts/y35a/diagnostic_launchd_beacon.py` copies an unpacked root tree to a new directory and adds a RunAtLoad LaunchDaemon that runs `/bin/cat` on a marker file to `/dev/console`. It adds no Mach-O and does not change the TrustCache. Default off; frozen exp43/exp44 packages do not call it.

Serial evidence: `Y35A-BEACON launchd-alive <tag>`.
