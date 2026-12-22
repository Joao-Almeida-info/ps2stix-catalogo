// PS2 Console 3.7: nota da critica (IGDB aggregated_rating) por jogo.
// Recebe {jogos:[{serial:"SLUS_205.00", nome:"..."}]} (ate 40), guarda cada resultado em public.notas_jogos
// e devolve {notas:{serial: 0-100 | null}}. So busca no IGDB o que ainda nao esta guardado
// (um jogo sem nota e procurado de novo depois de 90 dias). Chaves: IGDB_CLIENT_ID e IGDB_CLIENT_SECRET.
const SB_URL = Deno.env.get("SUPABASE_URL")!;
const SB_KEY = Deno.env.get("SUPABASE_SERVICE_ROLE_KEY")!;
const ID_RE = /^[A-Z]{4}_\d{3}\.\d{2}$/;
let token = "", tokenAte = 0;

const json = (o: unknown, status = 200) =>
  new Response(JSON.stringify(o), { status, headers: { "Content-Type": "application/json" } });

async function twitchToken(cid: string, sec: string): Promise<string> {
  if (token && Date.now() < tokenAte) return token;
  const r = await fetch(`https://id.twitch.tv/oauth2/token?client_id=${encodeURIComponent(cid)}&client_secret=${encodeURIComponent(sec)}&grant_type=client_credentials`, { method: "POST" });
  if (!r.ok) throw new Error(`twitch ${r.status}`);
  const j = await r.json();
  token = j.access_token; tokenAte = Date.now() + (j.expires_in - 600) * 1000;
  return token;
}

const norm = (s: string) => s.toLowerCase().normalize("NFD").replace(/[\u0300-\u036f]/g, "").replace(/[^a-z0-9]+/g, " ").trim();

async function igdb(nome: string, cid: string, tok: string): Promise<{ id: number | null; nota: number | null }> {
  const q = nome.replace(/["\\]/g, " ").slice(0, 120);
  const body = `search "${q}"; fields name,aggregated_rating,aggregated_rating_count; where platforms = (8); limit 8;`;
  const r = await fetch("https://api.igdb.com/v4/games", { method: "POST", headers: { "Client-ID": cid, Authorization: `Bearer ${tok}`, "Content-Type": "text/plain" }, body });
  if (r.status === 429) { await new Promise((ok) => setTimeout(ok, 1200)); return igdb(nome, cid, tok); }
  if (!r.ok) throw new Error(`igdb ${r.status}`);
  const lista: { id: number; name: string; aggregated_rating?: number }[] = await r.json();
  if (!lista.length) return { id: null, nota: null };
  const alvo = norm(nome);
  const g = lista.find((x) => norm(x.name) === alvo) ?? lista[0];
  return { id: g.id, nota: g.aggregated_rating != null ? Math.round(g.aggregated_rating) : null };
}

async function db(path: string, init: RequestInit = {}) {
  return fetch(`${SB_URL}/rest/v1/${path}`, { ...init, headers: { apikey: SB_KEY, Authorization: `Bearer ${SB_KEY}`, "Content-Type": "application/json", ...(init.headers ?? {}) } });
}

Deno.serve(async (req) => {
  if (req.method !== "POST") return json({ erro: "use POST" }, 405);
  const cid = Deno.env.get("IGDB_CLIENT_ID"), sec = Deno.env.get("IGDB_CLIENT_SECRET") ?? Deno.env.get("IGDB_CLIENT_SECRECT");   // aceita o nome com a letra trocada
  if (!cid || !sec) {   // so os NOMES parecidos (nunca os valores), para achar erro de digitacao
    const nomes = Object.keys(Deno.env.toObject()).filter((k) => /igdb|twitch|client|secret/i.test(k) && !k.startsWith("SUPABASE"));
    return json({ erro: "sem chaves IGDB_CLIENT_ID / IGDB_CLIENT_SECRET", nomes_parecidos: nomes }, 503);
  }
  let entrada: { jogos?: { serial?: string; nome?: string }[] };
  try { entrada = await req.json(); } catch { return json({ erro: "json invalido" }, 400); }
  const jogos = (entrada.jogos ?? []).filter((j) => j.serial && ID_RE.test(j.serial) && j.nome).slice(0, 40) as { serial: string; nome: string }[];
  if (!jogos.length) return json({ notas: {} });

  const lista = jogos.map((j) => `"${j.serial}"`).join(",");
  const r = await db(`notas_jogos?select=serial,nota,buscado_em&serial=in.(${encodeURIComponent(lista)})`);
  if (!r.ok) return json({ erro: `banco ${r.status}` }, 500);
  const guardados: { serial: string; nota: number | null; buscado_em: string }[] = await r.json();
  const notas: Record<string, number | null> = {};
  const velho = Date.now() - 90 * 86400 * 1000;
  for (const g of guardados) if (g.nota != null || Date.parse(g.buscado_em) > velho) notas[g.serial] = g.nota;

  const faltam = jogos.filter((j) => !(j.serial in notas));
  if (faltam.length) {
    const tok = await twitchToken(cid, sec);
    const novos = [];
    for (const j of faltam) {
      try {
        const x = await igdb(j.nome, cid, tok);
        notas[j.serial] = x.nota;
        novos.push({ serial: j.serial, nome: j.nome, igdb_id: x.id, nota: x.nota, buscado_em: new Date().toISOString() });
      } catch (e) { console.log("falhou", j.serial, String(e)); }
      await new Promise((ok) => setTimeout(ok, 300));   // IGDB: no maximo 4 por segundo
    }
    if (novos.length) await db("notas_jogos?on_conflict=serial", { method: "POST", headers: { Prefer: "resolution=merge-duplicates" }, body: JSON.stringify(novos) });
  }
  return json({ notas });
});
