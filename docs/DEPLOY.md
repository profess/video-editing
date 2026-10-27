# Deploying Prompt Arena to the UMD VM

Written for whoever on the team has VM access. This setup was tested locally with `DOMAIN=localhost` (2026-10-27). It has not yet been run on the VM, because the person writing it had no access.

## What runs

```text
internet ──443/80──► caddy (HTTPS, Let's Encrypt) ──► frontend (nginx: UI + /api proxy) ──► backend (FastAPI) ──► db (MariaDB)
                     edge network                    edge + web networks                  web + internal       internal only
```

- **Caddy** is the only service with public ports.
- **The database** sits on an internal-only network, so only the backend can reach it.
- **The backend** is on the `web` network as well, because it has to call NRP.

## One-time setup

1. **Install Docker Engine and the Compose plugin** (v2.24 or newer, because the override uses `!reset`).
2. **Point DNS for the VM's hostname at its public IP,** and open ports 80 and 443. Caddy needs both to get a certificate.
3. **Clone the repo and create `.env` next to `docker-compose.yml`:**

   ```bash
   cp .env.example .env
   ```

   Then set these:

   | Variable | Value |
   | --- | --- |
   | `DOMAIN` | the VM's hostname, for example `arena.cs.umd.edu` |
   | `JWT_SECRET` | output of `python3 -c 'import secrets; print(secrets.token_urlsafe(48))'` |
   | `NRP_API_KEY` | the team's NRP token |
   | `MARIADB_PASSWORD`, `MARIADB_ROOT_PASSWORD` | new random values (not the defaults) |
   | `ADMIN_USERNAMES` | comma-separated admin usernames |
   | `EDGE_SUBNET` | only if `10.203.0.0/24` is already used on the VM (`docker network inspect …`) |

4. **Start it:**

   ```bash
   docker compose -f docker-compose.yml -f docker-compose.prod.yml up -d --build
   ```

   The backend runs migrations and the seed on start, and refuses to start with the default JWT secret.

5. **Check it:**
   - `curl https://$DOMAIN/api/health?deep=1` should return `"status":"ok"` and `"llm":"ok"`.
   - Register the admin account in the browser, then register a grader test account and add its credentials to the README.

## Updating

```bash
git pull
docker compose exec db mariadb-dump -u root -p"$MARIADB_ROOT_PASSWORD" arena > backup-$(date +%F).sql   # before every migration
docker compose -f docker-compose.yml -f docker-compose.prod.yml up -d --build
```

Back up before every update. MariaDB cannot roll back DDL (plans/02, D12), so a migration that fails halfway leaves a half-applied schema. To restore: `docker compose exec -T db mariadb -u root -p"$MARIADB_ROOT_PASSWORD" arena < backup-….sql`.

## Troubleshooting

| Symptom | Cause |
| --- | --- |
| Caddy logs `obtaining certificate … timeout` | Port 80 or 443 is blocked, or DNS doesn't point at the VM yet |
| `invalid pool request: Pool overlaps` | `EDGE_SUBNET` clashes with an existing Docker network; choose another /24 |
| Every login is throttled at once | nginx isn't trusting Caddy, so every client looks like the same IP; check that `TRUSTED_PROXY` matches `EDGE_SUBNET` |
| `/api/health?deep=1` says `degraded` | NRP is unreachable or the key is wrong; matches will be voided (`judge_failed`) until it recovers |
| `docker compose … down` fails with `required variable DOMAIN is missing` | The production override needs `DOMAIN` and `JWT_SECRET` set even to stop; run it from the directory with `.env` |
| Matches stuck in `judging` after a restart | Known limitation (README); recovery comes with plans/07 |
