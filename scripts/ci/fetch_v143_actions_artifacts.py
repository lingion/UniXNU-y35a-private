#!/usr/bin/env python3
"""Read artifact metadata for one numeric run in the fixed kernel repository."""
import json
import os
import sys
import urllib.request


def main():
    run_id, = sys.argv[1:]
    if not run_id.isascii() or not run_id.isdecimal():
        raise SystemExit('run id must contain ASCII decimal digits')
    request = urllib.request.Request(
        'https://api.github.com/repos/lingion/UniXNU-y35a-private/actions/runs/' + run_id + '/artifacts?per_page=100',
        headers={'Authorization': 'Bearer ' + os.environ['GH_TOKEN'],
                 'Accept': 'application/vnd.github+json', 'User-Agent': 'UniXNU-v143-artifact-metadata',
                 'X-GitHub-Api-Version': '2022-11-28'})
    opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))
    with opener.open(request, timeout=30) as response:
        data = json.load(response)
    if data.get('total_count') != len(data.get('artifacts', [])):
        raise SystemExit('artifact metadata is incomplete')
    print(json.dumps(data))


if __name__ == '__main__':
    main()
