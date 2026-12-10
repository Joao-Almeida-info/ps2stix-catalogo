# ps2stix-catalogo

Conversor automático da loja PS2Stix. Todo dia o GitHub Actions:

1. consulta os lançamentos de cada homebrew listado em `apps.json`;
2. baixa o arquivo (.7z, .zip, .tar.gz ou ELF direto) e extrai o ELF;
3. salva em `dist/` e gera o `catalog.json` com links `raw.githubusercontent.com`.

O PS2 só baixa o ELF pronto: nada de descompactar no console.

## Como ativar

1. Crie um repositório público no GitHub chamado `ps2stix-catalogo` e envie estes arquivos.
2. Em **Actions**, abra "Atualizar catalogo PS2Stix" e clique em **Run workflow**.
3. No `config.json` do PS2Stix, coloque:
   `"catalogUrl": "https://raw.githubusercontent.com/SEU_USUARIO/ps2stix-catalogo/main/catalog.json"`
4. No PS2: Loja > Atualizar catálogo.

## Adicionar um app

Inclua um item em `apps.json`:

- `repo`: dono/repositório no GitHub
- `tag`: `latest-stable` (último lançamento estável) ou o nome exato de uma tag
- `asset`: expressão regular com o nome do arquivo do lançamento
- `inner`: expressão regular do arquivo a tirar de dentro do pacote (omita se o asset já for o ELF)
- `file`: nome com que ele fica em `dist/`
- `dest`: onde o PS2Stix grava no console

Se a versão nova de um app falhar, o catálogo mantém a anterior.

## Créditos das ROMs livres

As ROMs são baixadas dos lançamentos oficiais publicados pelos próprios autores, que as distribuem de graça:

- Skyland e Blind Jump: Evan Bowman (github.com/evanbowman)
- Thwaite e Concentration Room: Damian Yerrick / pinobatch (github.com/pinobatch)
