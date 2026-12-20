# CI Documentation

## Releases

```mermaid
sequenceDiagram
  Wyvern Repo->>Actions: PR is merged or commit is pushed to master
  Actions->>Wyvern Repo: Increment latest tag and push, create a draft release
  Actions->>Actions: Kicked off pipeline on the tag push, build relevant configs
  Actions->>Wyvern Repo: Rename and upload artifacts to draft release, publish the release
  Actions->>Discord: Announce release via a WebHook
  Wyvern Repo->>Web API: POST webhook to API informing it that a new release has occurred
  Web API->>Web API: Update cache with new release
```
