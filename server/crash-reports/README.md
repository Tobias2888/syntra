# Crash report server

Receives the crash reports of SYNTRA. Python 3.11 or newer, no other packages.

```bash
python3 server.py --folder reports --port 8080      # run it
python3 server.py --folder reports --list           # show the crashes, most frequent first
python3 test_server.py                              # tests
```

With Docker:

```bash
docker build -t syntra-crash-reports .
docker run -d --restart unless-stopped --name syntra-crash-reports -p 127.0.0.1:8080:8080 --memory 256m \
    -v syntra-reports:/reports syntra-crash-reports
docker exec syntra-crash-reports python server.py --folder /reports --list
```

SYNTRA only sends to `https://`, so a reverse proxy with a certificate belongs in front, for example Caddy:

```
crashes.example.org {
    reverse_proxy 127.0.0.1:8080
}
```

`--behind-proxy` (set in the Dockerfile) takes the sender's address from the last entry of `X-Forwarded-For`. Only use it
if the server cannot be reached without the proxy, otherwise anyone can get around the limit per sender.

Then start SYNTRA with the environment variable `SYNTRA_SERVER=crashes.example.org`. A port or path can follow
(`example.org:8443`, `example.org/syntra`); reports are sent to `/v1/crash` below it. Without the variable, or if it is empty,
SYNTRA uses `syntra.tobias.hofinga.at`. For tests on the same computer `SYNTRA_SERVER=http://127.0.0.1:8080` works too.

## What is accepted
Only `POST /v1/crash` with a JSON object of at most 32 KB that has exactly the fields `format`, `id`, `version`, `system`,
`seconds`, `reason`, `message` and `stack`, each with a fixed type, length and allowed characters, and at least one stack
frame of SYNTRA. Everything else is refused. Nothing can be downloaded from the server.

Limits: 10 reports per sender and hour, 50 stored reports per problem, 2000 problems. This keeps the storage below about
3 GB in the worst case. Addresses are never stored; the hourly limit only keeps salted hashes in memory.

SYNTRA is open source, so a server cannot prove that a report is genuine: someone could imitate one by hand. The checks make
sure that all they can leave behind is a small, harmless text. Treat the contents as untrusted.

## Reading a stack
Frames look like `SYNTRA(+0x12ab)`. With the unstripped program of exactly that release:
`addr2line -Cfpie SYNTRA 0x12ab`.
