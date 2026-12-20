"""Only a merged master PR with one release label requests a stable version."""

import json
import os
import re
import subprocess


def git(*args):
    return subprocess.check_output(["git", *args], text=True).splitlines()


def resolve(event_name, sha):
    if event_name == "push":
        repo = os.environ["GITHUB_REPOSITORY"]
        url = f"repos/{repo}/commits/{sha}/pulls"
        prs = [
            p for p in json.loads(subprocess.check_output(["gh", "api", url]))
            if p["merged_at"] and p["merge_commit_sha"] == sha
            and p["base"]["ref"] == "master" and p["base"]["repo"]["full_name"] == repo
        ]
        if not prs:
            return
        pr, = prs
    elif event_name == "pull_request":
        with open(os.environ["GITHUB_EVENT_PATH"]) as event:
            pr = json.load(event)["pull_request"]
    else:
        return

    labels = {label["name"] for label in pr["labels"]} & {"release:major", "release:minor", "release:patch"}
    if len(labels) > 1:
        raise SystemExit("Choose only one release label")
    if not labels or event_name != "push":
        return

    for tag in git("tag", "--merged", "origin/master", "--sort=-version:refname", "-l", "v*"):
        if not re.fullmatch(r"v\d+\.\d+\.\d+", tag):
            continue
        if git("rev-list", "-1", tag) == [sha]:
            return tag[1:]  # Retry the same version after a partial publish.
        subprocess.run(["git", "merge-base", "--is-ancestor", tag, sha], check=True)
        major, minor, patch = map(int, tag[1:].split("."))
        return {
            "release:major": f"{major + 1}.0.0",
            "release:minor": f"{major}.{minor + 1}.0",
            "release:patch": f"{major}.{minor}.{patch + 1}",
        }[labels.pop()]
    return "0.1.0"


if __name__ == "__main__":
    event = os.environ["GITHUB_EVENT_NAME"]
    sha = os.environ["GITHUB_SHA"]
    stable = resolve(event, sha)
    version = (stable or sha[:7]) if event == "push" else f"0.0.0.dev{os.environ['GITHUB_RUN_NUMBER']}"
    with open(os.environ["GITHUB_OUTPUT"], "a") as output:
        print(f"version={version}", file=output)
        print(f"stable={stable or ''}", file=output)
