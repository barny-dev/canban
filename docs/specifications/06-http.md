# canban — 06: HTTP API

Status: proposed implementation specification · 2026-12-26
Source: [design.md](design.md), section 10 and roadmap. Requires [02](02-daemon-cli.md), [04](04-live-updates.md). No dependency on MCP except shared contract.


> Planned stage: commands, examples, interfaces and acceptance scenarios describe future behavior, not a currently available product.

## 1. Deliverable and deployment

Optional HTTP/1.1 REST and Server-Sent Events hosted by canband. Disabled by default; `canband --http 127.0.0.1:7654` starts listener alongside IPC after database recovery; support IPv6 loopback and explicit address:port, never default wildcard. Run parser/connection lifecycle on same libuv loop; use a vetted HTTP parser (llhttp candidate) or small embedded library after testing portability and limits. Do not implement ad hoc HTTP parsing. src/http/{server,router,request,response,auth,sse}. No browser UI, OAuth service, multi-user roles, WebSockets, direct store access, TLS termination, or public internet deployment by default.

Use same worker queue and service dispatch as IPC (stage 02); neither query nor write has different business rules. HTTP listener bind failure is explicit startup failure if requested, not silent degradation. Integrate graceful shutdown (stop listener, SSE disconnect, drain admitted writes).

## 2. API v1

All responses application/json (UTF-8) except 204 and SSE. JSON body matches canonical params minus path identity; result envelope {"data":..., "sequence":N, "changed":true} for mutations, data/sequence/next_offset for queries. Errors {"error":{"code":"conflict","message":"...","details":{...}}}. IDs accepted per 02: board ID/prefix, card ID/reference. Exact path decoding once and validated; no filesystem paths. Board scope always explicit for creation and column/label operations. Canonical routes:

| Method | Path | Service |
|---|---|---|
| GET / POST | /v1/boards | board.list / board.create |
| GET / PATCH / DELETE | /v1/boards/{board} | board.get / update / delete |
| POST | /v1/boards/{board}/columns | column.add |
| PATCH / DELETE | /v1/boards/{board}/columns/{column} | column.update / delete |
| POST | /v1/boards/{board}/columns/{column}/move | column.move |
| POST | /v1/boards/{board}/labels | label.add |
| PATCH / DELETE | /v1/boards/{board}/labels/{label} | label.update / delete |
| GET / POST | /v1/boards/{board}/cards | card.list / create |
| GET / PATCH / DELETE | /v1/cards/{card} | card.get / update / delete |
| POST | /v1/cards/{card}/move | card.move |
| GET | /v1/events | subscribe (SSE) |

GET board/cards supports filters column, label, assignee, search, limit, offset, at_sequence as 02. GET board accepts at_sequence. Reject duplicate or unknown query fields. PATCH body is {"patch":{...},"expected_revision":7}, move body {"column":"done","expected_revision":7}, structural updates/checks use board revision. Create no guard. DELETE passes expected_revision and optional relocate_to via query parameters (do not rely on DELETE bodies). Board/column/label delete is explicit irreversible request; no additional hidden confirmation in transport. Optional expected_revision for compatibility with base service; document strongly recommended for unattended clients. A valid no-op returns 200 with changed:false, current sequence. No ETag/If-Match or alternate revision system initially. POST create returns 201 and Location using immutable ID; deletes return 200 result with sequence/tombstone (not 204 so clients see sequence). Status mapping: 400 invalid_argument, 404 not_found, 409 conflict/already_exists/wip_limit, 413 too_large, 422 exhausted, 503 busy/unavailable, 500 corrupt/io_error/internal/outcome_unknown (body code preserves uncertainty), 401 missing/invalid token, 403 forbidden, 405 invalid method + Allow, 415 unsupported content type. Unknown route 404. Reject unsupported API version. Return Cache-Control:no-store.

## 3. Security and HTTP limits

Proposed stricter-than-source rule: require random 256-bit bearer token for ALL HTTP requests, including loopback, to avoid drive-by local API writes. On first explicit HTTP enable generate token into private per-root config file with secure permissions/DACL; optional --http-token-file accepts an existing private file; never expose token on command line, log or URL. `Authorization: Bearer <token>`, constant-time compare exact decoded bytes/string. Missing/unreadable config fails closed. Token rotate by replacing config and restarting; no live rotation endpoint. Non-loopback additionally needs --allow-remote explicit acknowledgement and documented TLS reverse proxy or trusted encrypted transport; refuse wildcard unless opted in. Recommended bind loopback behind local TLS reverse proxy, authenticate end clients with same token. No trust of forwarded headers; no CORS wildcard, no cookies, no browser ambient credential handling. Reject Origin for cross-origin browsers (or no CORS response and require token; choose reject non-empty Origin by default). No OPTIONS enabling cross-origin calls. HTTP management/daemon.stop never exposed. Single-user token grants all board access, not per-board authorization. Don't leak secrets in server errors.

Cap request-line/header total 16 KiB, body 4 MiB, nesting/JSON limits as 02, idle read deadline 10s, request deadline 30s configurable, max 64 HTTP connections and 16 SSE by default; saturating returns 503. Reject ambiguous Content-Length/Transfer-Encoding, duplicate Content-Length, invalid request targets/percent encoding, oversized body before allocation where possible. If parser supports chunked bodies, enforce decoded body bound and reject malformed chunks; otherwise explicitly reject. Disable pipelining initially; one request at a time per keep-alive connection, close on protocol violations. Outgoing queue cap 8 MiB per peer. Avoid path traversal and control characters in Location/header values; only validated IDs. No raw HTML output. Request logs method, route template, status, duration, request ID, not body/query/token. No automatic mutation retry after transport errors.

## 4. SSE

GET /v1/events authenticated, response text/event-stream, no-store, disable buffering (document reverse proxy settings), connection stays open. Use same worker barrier and subscription registry as IPC. First event event: subscribed with data JSON containing database_id, daemon_instance_id, sequence S; then event: transaction.committed, id: durable sequence decimal, data: stage 04 event envelope JSON on one line, blank line terminates. Use comment heartbeats every 15s (no sequence). All commits emitted after durability; no filtered stream and no retained replay. On reconnect or Last-Event-ID, always send subscribed marker with current S; explicitly document full snapshot required, never imply missed events replayed. Client fetches stable paginated snapshot with at_sequence and buffers events per 04. Standard browser EventSource cannot attach arbitrary Authorization header; use fetch streaming or server-side proxy; do not put tokens in query strings. On backlog/timeout close stream so clients resync. Unsubscribe on socket close and shutdown. Tests verify exact SSE framing, order, loss and heartbeats.

## 5. Implementation and acceptance

1. HTTP library portability spike; route parsing, body limits and status mapping tests; authentication and token file permissions.
2. REST handlers through shared service; golden request/response fixtures, integration tests against CLI mutations and restart; test revisions, WIP, pagination, missing/invalid token, loopback/default disabled, remote opt-in.
3. SSE barrier, slow client handling, heartbeats, reconnect snapshot; verify changes from HTTP/CLI/MCP all arrive once per transaction and stream sequence matches persisted data.
4. Abuse tests: invalid encoding, oversized/truncated requests, slow headers, duplicate/conflicting lengths, excessive requests, arbitrary paths, Origin/no auth, dropped connection during mutation. Ensure parser buffers bounded, shutdown clean.
5. Add API examples using curl with token from protected file/environment, reverse proxy guidance and OpenAPI 3.x description generated or maintained against fixtures.

Exit: authenticated optional HTTP interface exercises same domain, returns machine-readable errors, SSE observes durable commits; no new database semantics or unprotected remote listener. TLS proxy, production multi-user authentication, pagination cursors and event replay beyond v1 deferred.
