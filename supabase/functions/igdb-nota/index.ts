// PS2 Console 3.7: nota da critica (IGDB aggregated_rating) por jogo.
// Recebe {jogos:[{serial:"SLUS_205.00", nome:"..."}]} (ate 40), guarda cada resultado em public.notas_jogos
// e devolve {notas:{serial: 0-100 | null}, fichas:{serial:{ano, genero, jogadores}}} (3.7: ficha do jogo). So busca no IGDB o que ainda nao esta guardado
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

// generos do IGDB em portugues (o primeiro vira a "pasta" no PS2)
const GEN: Record<string, string> = { "Fighting": "Luta", "Sport": "Esporte", "Racing": "Corrida", "Shooter": "Tiro", "Role-playing (RPG)": "RPG",
  "Adventure": "Aventura", "Platform": "Plataforma", "Puzzle": "Quebra-cabeca", "Strategy": "Estrategia", "Real Time Strategy (RTS)": "Estrategia",
  "Turn-based strategy (TBS)": "Estrategia", "Simulator": "Simulacao", "Hack and slash/Beat 'em up": "Briga", "Music": "Musica", "Arcade": "Arcade",
  "Tactical": "Tatico", "Quiz/Trivia": "Perguntas", "Pinball": "Pinball", "Card & Board Game": "Cartas", "Indie": "Indie", "Point-and-click": "Aventura", "Visual Novel": "Historia" };
type Ficha = { ano: number | null; genero: string | null; jogadores: string | null };
const norm = (s: string) => s.toLowerCase().normalize("NFD").replace(/[\u0300-\u036f]/g, "").replace(/[^a-z0-9]+/g, " ").trim();

async function igdb(nome: string, cid: string, tok: string): Promise<{ id: number | null; nota: number | null } & Ficha> {
  const q = nome.replace(/["\\]/g, " ").slice(0, 120);
  const body = `search "${q}"; fields name,aggregated_rating,first_release_date,genres.name,game_modes.name,multiplayer_modes.offlinemax,multiplayer_modes.offlinecoopmax; where platforms = (8); limit 8;`;
  const r = await fetch("https://api.igdb.com/v4/games", { method: "POST", headers: { "Client-ID": cid, Authorization: `Bearer ${tok}`, "Content-Type": "text/plain" }, body });
  if (r.status === 429) { await new Promise((ok) => setTimeout(ok, 1200)); return igdb(nome, cid, tok); }
  if (!r.ok) throw new Error(`igdb ${r.status}`);
  // deno-lint-ignore no-explicit-any
  const lista: any[] = await r.json();
  if (!lista.length) return { id: null, nota: null, ano: null, genero: null, jogadores: null };
  const alvo = norm(nome);
  const g = lista.find((x) => norm(x.name) === alvo) ?? lista[0];
  const ano = g.first_release_date ? new Date(g.first_release_date * 1000).getUTCFullYear() : null;
  const gens: string[] = (g.genres ?? []).map((x: { name: string }) => GEN[x.name] ?? x.name);
  let max = 1;
  for (const m of g.multiplayer_modes ?? []) max = Math.max(max, m.offlinemax ?? 0, m.offlinecoopmax ?? 0);
  const modos: string[] = (g.game_modes ?? []).map((x: { name: string }) => x.name);
  if (max === 1 && modos.some((x) => /Split screen|Multiplayer/i.test(x))) max = 2;
  const jogadores = max > 1 ? `1 a ${max}` : (modos.length ? "1" : null);
  return { id: g.id, nota: g.aggregated_rating != null ? Math.round(g.aggregated_rating) : null, ano, genero: gens[0] ?? null, jogadores };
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
  const r = await db(`notas_jogos?select=serial,nota,buscado_em,ano,genero,jogadores,ficha&serial=in.(${encodeURIComponent(lista)})`);
  if (!r.ok) return json({ erro: `banco ${r.status}` }, 500);
  const guardados: ({ serial: string; nota: number | null; buscado_em: string; ficha: boolean } & Ficha)[] = await r.json();
  const notas: Record<string, number | null> = {}, fichas: Record<string, Ficha> = {};
  const velho = Date.now() - 90 * 86400 * 1000;
  for (const g of guardados) if (g.ficha && (g.nota != null || Date.parse(g.buscado_em) > velho)) { notas[g.serial] = g.nota; fichas[g.serial] = { ano: g.ano, genero: g.genero, jogadores: g.jogadores }; }

  const faltam = jogos.filter((j) => !(j.serial in notas));
  if (faltam.length) {
    const tok = await twitchToken(cid, sec);
    const novos = [];
    for (const j of faltam) {
      try {
        const x = await igdb(j.nome, cid, tok);
        notas[j.serial] = x.nota; fichas[j.serial] = { ano: x.ano, genero: x.genero, jogadores: x.jogadores };
        novos.push({ serial: j.serial, nome: j.nome, igdb_id: x.id, nota: x.nota, ano: x.ano, genero: x.genero, jogadores: x.jogadores, ficha: true, buscado_em: new Date().toISOString() });
      } catch (e) { console.log("falhou", j.serial, String(e)); }
      await new Promise((ok) => setTimeout(ok, 300));   // IGDB: no maximo 4 por segundo
    }
    if (novos.length) await db("notas_jogos?on_conflict=serial", { method: "POST", headers: { Prefer: "resolution=merge-duplicates" }, body: JSON.stringify(novos) });
  }
  return json({ notas, fichas });
});
