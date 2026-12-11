// The lobby of MidV Recomp's linked play: a list of open rooms (pc/docs/NETWORK.md, pc/src/net/room.cpp).
// A Cloudflare Worker with one KV namespace bound as ROOMS; both are within Cloudflare's free plan.
//
//   GET    /rooms?game=usa|world|offroad                              -> lines "address|port|cabinets|players|name"
//   POST   /rooms?game=..&port=..&cabinets=..&players=..&name=..      -> "ok"   (the address is the caller's own)
//   DELETE /rooms?port=..                                             -> "ok"
//
// A room stays listed for twelve minutes after it was last announced; a host announces every five. The list is one
// value in KV (the free plan allows 1000 writes a day: one per announcement, so about three rooms open all day, or many
// short ones). Nothing but the room's public address, port, game and name is kept, and nothing is logged.
const TTL = 12 * 60 * 1000, MAX_ROOMS = 200;
const GAMES = ["usa", "world", "offroad"];
const text = (body, status = 200) => new Response(body, { status, headers: { "content-type": "text/plain; charset=utf-8", "cache-control": "no-store" } });
const clean = (s) => (s || "").replace(/[^\x20-\x7e]/g, "").replace(/[|&=?#%]/g, "").slice(0, 24);
const int = (s, lo, hi, d) => { const n = parseInt(s, 10); return Number.isFinite(n) ? Math.min(hi, Math.max(lo, n)) : d; };

export default {
  async fetch(request, env) {
    const url = new URL(request.url);
    if (url.pathname !== "/rooms") return text("MidV Recomp lobby\n", url.pathname === "/" ? 200 : 404);
    const now = Date.now();
    let rooms = [];
    try { rooms = JSON.parse((await env.ROOMS.get("rooms")) || "[]"); } catch (e) { rooms = []; }
    rooms = rooms.filter((r) => now - r.t < TTL);
    const q = url.searchParams;
    if (request.method === "GET") {
      const game = q.get("game");
      return text(rooms.filter((r) => !game || r.g === game).map((r) => [r.a, r.p, r.c, r.n, r.name].join("|")).join("\n") + "\n");
    }
    const address = request.headers.get("cf-connecting-ip") || "";
    if (!/^\d+\.\d+\.\d+\.\d+$/.test(address)) return text("this lobby lists IPv4 addresses only\n", 400);
    const port = int(q.get("port"), 1, 65535, 0);
    if (!port) return text("no port\n", 400);
    rooms = rooms.filter((r) => !(r.a === address && r.p === port));
    if (request.method === "POST") {
      const game = q.get("game");
      if (!GAMES.includes(game)) return text("unknown game\n", 400);
      if (rooms.filter((r) => r.a === address).length >= 4) return text("too many rooms from this address\n", 429);
      if (rooms.length >= MAX_ROOMS) return text("the lobby is full\n", 503);
      rooms.push({ a: address, p: port, g: game, c: int(q.get("cabinets"), 2, 4, 2), n: int(q.get("players"), 1, 4, 1), name: clean(q.get("name")) || "Room", t: now });
    } else if (request.method !== "DELETE") return text("GET, POST or DELETE\n", 405);
    await env.ROOMS.put("rooms", JSON.stringify(rooms));
    return text("ok\n");
  },
};
