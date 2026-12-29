---
name: release-publishing
description: How foo_js_panel releases reach foobar2000.org (n8n workflow, component id, required repo variables, secrets and runner). Use when a release did not publish or the publishing setup changes.
---

# Release publishing

- `release.yml`'s `notify-n8n` posts each release to the shared n8n workflow
  `infra-foundations/n8n/foobar2000_publish/` (webhook `/webhook/foobar2000-component-release`,
  the same for every component), which uploads it to foobar2000.org component **359**. The id
  lives only in that workflow's `Resolve Component` map, keyed by the repo in the payload's
  `asset_url`, and it rejects a payload whose `asset_name` isn't `foo_js_panel_<version>`, so a
  release can't land on another component. Needs the repo variable `FOOBAR_ORG_PUBLISH=true`, the
  secrets `N8N_FOOBAR_RELEASE_WEBHOOK_URL` (that webhook's LAN URL) and
  `N8N_FOOBAR_RELEASE_WEBHOOK_SECRET` (the shared one), and the homelab runner
  `github-runner-js-panel` (infra-foundations `github_runner_instances`).
