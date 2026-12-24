#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Publish the draft GitHub release of a tag, once it is ready (make release-publish TAG=vX.Y.Z).

  release_publish.py TAG --asset NAME... [--workflow release.yml] [--branch main] [--watch pages.yml]

It publishes only when all of these hold, and otherwise says which does not and exits 1:
  - TAG is vX.Y.Z, a tag here, pushed to origin on the same commit, and that commit is on origin/BRANCH;
  - the newest run of the release workflow on that commit has completed and succeeded;
  - the release TAG is a draft and carries every --asset.
A release published already is nothing to do (exit 0). Publishing makes it the latest release; with --watch it then
follows the run of that workflow which the publish starts (the site's deploy), and exits 1 if that run fails."""
import argparse
import datetime
import json
import re
import subprocess
import sys
import time


def run_cmd(cmd):
    p = subprocess.run(cmd, capture_output=True, text=True)
    return p.returncode, p.stdout, p.stderr


def _json(out):
    try:
        return json.loads(out)
    except ValueError:
        return None


def publish(tag, assets, run=run_cmd, say=print, workflow="release.yml", branch="main", watch="", wait=60):
    def no(why):
        say("release-publish: " + why)
        return 1

    if not re.fullmatch(r"v\d+\.\d+\.\d+", tag or ""):
        return no("TAG=%s: give the version as vX.Y.Z, e.g. make release-publish TAG=v0.6.7" % (tag or ""))

    code, out, _ = run(["git", "rev-parse", "-q", "--verify", "refs/tags/%s^{commit}" % tag])
    sha = out.strip()
    if code != 0 or not sha:
        return no("no tag %s here: tag the release commit (git tag -a %s -m %s) and push it" % (tag, tag, tag))
    code, out, err = run(["git", "ls-remote", "--tags", "origin", "refs/tags/%s" % tag, "refs/tags/%s^{}" % tag])
    if code != 0:
        return no("cannot reach origin: " + err.strip())
    refs = dict(reversed(line.split("\t")) for line in out.splitlines() if "\t" in line)
    remote = refs.get("refs/tags/%s^{}" % tag) or refs.get("refs/tags/%s" % tag)
    if not remote:
        return no("%s is not on origin: git push origin %s" % (tag, tag))
    if remote != sha:
        return no("%s on origin names another commit (%s) than here (%s)" % (tag, remote[:7], sha[:7]))
    run(["git", "fetch", "-q", "origin", branch])
    code, _, _ = run(["git", "merge-base", "--is-ancestor", sha, "origin/" + branch])
    if code != 0:
        return no("%s (%s) is not on origin/%s: release from %s" % (tag, sha[:7], branch, branch))

    code, out, err = run(["gh", "run", "list", "--workflow", workflow, "--branch", tag, "--limit", "20",
                          "--json", "databaseId,status,conclusion,headSha,url"])
    runs = _json(out) if code == 0 else None
    if runs is None:
        return no("cannot list the runs of %s: %s" % (workflow, err.strip()))
    mine = [r for r in runs if r.get("headSha") == sha]
    if not mine:
        return no("no Release workflow run (%s) for %s yet: it starts when the tag is pushed" % (workflow, tag))
    last = mine[0]                                   # gh lists the newest first
    if last.get("status") != "completed":
        return no("the Release workflow is still running (%s): %s" % (last.get("status"), last.get("url")))
    if last.get("conclusion") != "success":
        return no("the Release workflow ended in %s: %s; fix it, then delete and push the tag again"
                  % (last.get("conclusion"), last.get("url")))

    code, out, err = run(["gh", "release", "view", tag, "--json", "isDraft,url,assets"])
    rel = _json(out) if code == 0 else None
    if rel is None:
        return no("no release %s on GitHub: %s" % (tag, (err.strip() or "the Release workflow made none")))
    if not rel.get("isDraft"):
        say("release-publish: %s is already published: %s" % (tag, rel.get("url")))
        return 0
    have = {a.get("name") for a in rel.get("assets") or []}
    missing = [a for a in assets if a not in have]
    if missing:
        return no("the draft %s lacks %s: %s" % (tag, ", ".join(missing), rel.get("url")))

    started = datetime.datetime.now(datetime.UTC) - datetime.timedelta(seconds=5)
    code, _, err = run(["gh", "release", "edit", tag, "--draft=false", "--latest"])
    if code != 0:
        return no("publishing %s failed: %s" % (tag, err.strip()))
    say("release-publish: %s published: %s" % (tag, rel.get("url")))
    if not watch:
        return 0

    # The publish starts the deploy: its run, the first created after the publish
    page = None
    for i in range(max(1, wait // 5 + 1)):
        code, out, _ = run(["gh", "run", "list", "--workflow", watch, "--event", "release", "--limit", "5",
                            "--json", "databaseId,createdAt,url"])
        for r in (_json(out) if code == 0 else None) or []:
            try:
                created = datetime.datetime.fromisoformat(r["createdAt"].replace("Z", "+00:00"))
            except (KeyError, ValueError):
                continue
            if created >= started:
                page = r
                break
        if page or i * 5 >= wait:
            break
        time.sleep(5)
    if not page:
        say("release-publish: no %s run seen yet; follow it with: gh run list --workflow %s" % (watch, watch))
        return 0
    say("release-publish: following %s: %s" % (watch, page.get("url")))
    code, _, _ = run(["gh", "run", "watch", str(page["databaseId"]), "--exit-status"])
    if code != 0:
        return no("%s failed: %s" % (watch, page.get("url")))
    say("release-publish: %s done" % watch)
    return 0


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("tag", nargs="?", default="")
    ap.add_argument("--asset", action="append", default=[])
    ap.add_argument("--workflow", default="release.yml")
    ap.add_argument("--branch", default="main")
    ap.add_argument("--watch", default="")
    a = ap.parse_args(argv)
    return publish(a.tag, a.asset, workflow=a.workflow, branch=a.branch, watch=a.watch)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
