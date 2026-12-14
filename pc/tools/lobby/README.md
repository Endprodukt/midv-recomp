# The lobby: a list of open rooms

Linked play (../../docs/NETWORK.md) works without this: an invite code, or the search on the local network. The lobby
adds a list of rooms on the internet that every player sees in the launcher (Network / Link, "Rooms in the lobby").
It is a small web service that somebody has to run; this one runs on Cloudflare's free plan and costs nothing.

It only lists rooms. The games still connect to the host directly, so the host's port has to be reachable (the game
opens it on the router by UPnP; a connection without a public address of its own - DS-Lite, carrier NAT - cannot host).

## Setting it up (once, about ten minutes)

1. Make a free account at https://dash.cloudflare.com/sign-up (an e-mail address, no payment details).
2. Install Node.js (https://nodejs.org), then in this folder:

   ```
   npx wrangler login
   npx wrangler kv namespace create ROOMS
   ```

   The second command prints an `id`. Put it into `wrangler.toml` in place of `PUT-THE-ID-OF-YOUR-KV-NAMESPACE-HERE`.
3. `npx wrangler deploy` - it prints the lobby's address, like `https://midv-lobby.<your name>.workers.dev`.
4. Put that address into the launcher (Network / Link, "Lobby (web address)") or `midvunit.ini`, `[network] lobby = ...`.
   Everyone who is to see the list needs the same address.

Test: open the address with `/rooms` at the end in a browser - an empty page is right. With a room open in a game it
shows a line like `203.0.113.7|7770|2|1|Room`.

## Limits

- Free plan: 100,000 requests and 1000 list changes a day. A host announces its room every five minutes: about three
  rooms open all day long, or many short ones. Beyond that the list stops changing until the next day.
- A room is listed with the host's public address: whoever has the lobby's address sees it.
- No accounts, no passwords, no chat. A room disappears twelve minutes after its game ended without saying so.
