# FabStyle no seu idioma, no seu PC, Mac e Steam Deck

[English](README.md) · [Deutsch](README.de.md) · [Español](README.es.md) · [Français](README.fr.md) · [Italiano](README.it.md) · **Português**

[![Apoie no Ko-fi](https://img.shields.io/badge/Ko--fi-apoie%20o%20projeto-FF5E5B?logo=ko-fi&logoColor=white)](https://ko-fi.com/gomualbe)
[![Última versão](https://img.shields.io/github/v/release/gomualbe/restyle-3d?include_prereleases&label=download)](https://github.com/gomualbe/restyle-3d/releases)

O **restyle-3d** permite jogar **FabStyle** (Nintendo 3DS, lançado apenas no Japão) em Windows, macOS
e Linux, em inglês, alemão, espanhol, francês, italiano ou português. Use sua própria cópia do jogo, abra o launcher, escolha um idioma e jogue.

> **Gostou do projeto?** Ele é gratuito e feito no meu tempo livre. Um café no
> [Ko-fi](https://ko-fi.com/gomualbe) ajuda a continuar. Obrigado a [quem nos apoia](SUPPORTERS.md)!

## O que você encontra

- **O jogo inteiro em seis idiomas** (inglês, alemão, espanhol, francês, italiano, português do Brasil): diálogos, menus, nomes, o glossário, botões e rótulos, nomes dos meses.
- **Legendas** no mesmo idioma nos vídeos e cenas com dublagem.
- **Configuração com um clique**: o launcher verifica sua cópia e escreve a tradução. Nada mais para baixar.
- **Uma só janela**: menu, configurações, controles, estados salvos e o jogo em si, no seu idioma. Teclado, mouse, toque e controles.
- **Vídeos fluidos**: o código do jogo é compilado uma vez para o seu computador (leva alguns minutos, opcional).
- **Windows x64**, **macOS com Apple Silicon** (macOS 12 ou posterior), **Linux x64** e **Steam Deck** (AppImage).
- O japonês original também está na mesma lista.

Você precisa do seu próprio dump **descriptografado** do cartucho japonês (CTR-P-AFVJ, `.3ds` ou `.cci`). Nenhum dado
do jogo está incluído.

## Jogadores

### Windows

1. Baixe `FabStyle-v<version>-Windows-x64.zip` na
   [página de Releases](https://github.com/gomualbe/restyle-3d/releases) e extraia onde quiser.
2. Abra `FabStyle.exe`.
3. Escolha seu dump, selecione um idioma na lista, confirme e clique em **Jogar**.

É isso. Os controles e a solução de problemas estão no `README.txt` dentro do zip.

### macOS (Apple Silicon)

1. Baixe `FabStyle-v<version>-macOS-arm64.zip` na
   [página de Releases](https://github.com/gomualbe/restyle-3d/releases) e extraia.
2. O FabStyle não é notarizado, então o macOS o bloqueia na primeira vez. No Terminal, execute
   `xattr -dr com.apple.quarantine ` seguido do caminho até `FabStyle.app` (arraste o app para a
   janela), ou use **Abrir Mesmo Assim** em Ajustes do Sistema > Privacidade e Segurança.
3. Abra `FabStyle.app` e siga os mesmos passos do Windows.

Dados, saves e logs ficam em `~/Library/Application Support/FabStyle/`.

### Linux (x64) e Steam Deck

1. Baixe `FabStyle-v<version>-Linux-x64.AppImage` na
   [página de Releases](https://github.com/gomualbe/restyle-3d/releases) e torne-o executável
   (Propriedades, ou `chmod +x`).
2. Abra-o e siga os mesmos passos do Windows.

No **Steam Deck** faça isso no modo desktop, incluindo a configuração, e depois adicione o AppImage ao Steam como um jogo que não é do Steam: a partir daí ele também inicia no modo jogo.

Requer glibc 2.35 ou posterior (SteamOS 3, Ubuntu 22.04, Debian 12, Fedora 36 ou mais recentes) e a biblioteca ALSA. Os mesmos arquivos também estão disponíveis em um zip. Dados, saves e logs ficam em `~/.local/share/fabstyle/`. A versão para Linux é nova: por favor, avise se houver problemas.

### RecompLauncher

O FabStyle também pode ser instalado pelo [RecompLauncher](https://recomplauncher.com): cada pacote inclui
`recomplauncher.json`. Marque um idioma durante a configuração e deixe **Vídeos fluidos** ativado para compilar o código dos vídeos nesse momento. "Jogar" abre o jogo diretamente; as configurações ficam na página do jogo.

### Vídeos fluidos

Após a configuração, o FabStyle oferece compilar uma vez o código do jogo com o
[3dsrecomp](https://github.com/fearkov/3dsrecomp) incluído (MIT): cerca de quatro minutos no Windows (com um compilador C llvm-mingw reduzido) ou um no Mac (com as Ferramentas de Linha de Comando da Apple, que ele oferece instalar). No Linux o compilador ([Zig](https://ziglang.org)) já está incluído. Os vídeos então rodam cerca de dez vezes mais rápido. Você pode pular essa etapa; o jogo continua funcionando.

## Versões

| Versão | Novidades |
|---------|------------|
| **v0.5.2** | Pelo launcher dá para apoiar o projeto: um quadro do Ko-fi com QR code. README em seis idiomas. |
| v0.5.1 | RecompLauncher: "Jogar" abre o jogo diretamente, as configurações e os vídeos fluidos ficam no launcher, e o AppImage funciona com ele. |
| v0.5.0 | Menu e jogo em uma única janela, página de controles, estados salvos, tudo no seu idioma; AppImage para Linux e Steam Deck. |
| v0.4.5 | Alemão, espanhol, francês e português do Brasil. |
| v0.4.1 | Italiano, uma lista de idiomas no launcher, uma primeira versão para Linux, entradas do glossário na letra correta, cerca de cem correções em inglês. |
| v0.4.0 | Nossa própria tradução para o inglês, incluída (sem download, sem patch de terceiros), legendas em inglês, nomes dos meses, menu de som em inglês. |
| v0.3.3 | macOS em Apple Silicon. |
| v0.3.2 | Vídeos fluidos gerados automaticamente após a instalação. |
| v0.3.1 | Primeira versão estável. |
| v0.3.0 | Primeira versão jogável, com o emulador [Zakuro](https://github.com/fearkov/zakuro) (v0.2.33, MIT). |

Todos os downloads: https://github.com/gomualbe/restyle-3d/releases

## Créditos

- **[Zakuro](https://github.com/fearkov/zakuro)** de fearkov (MIT) executa o jogo. A v0.2.33 está incluída
  no nosso programa, com pequenos patches nossos para as legendas e os menus (`packaging/zakuro/`).
- **[3dsrecomp](https://github.com/fearkov/3dsrecomp)** de fearkov (MIT) gera o código dos vídeos fluidos.
- **O texto em inglês** foi traduzido com Claude e corrigido manualmente. As legendas foram transcritas do
  áudio do jogo com whisper.cpp e traduzidas da mesma forma.
- **O texto em italiano** foi traduzido automaticamente com um modelo Qwen local, depois corrigido com Claude e
  manualmente. Não foi revisado por completo por uma pessoa: se encontrar um erro, abra uma issue.
- **Os textos em alemão, espanhol, francês e português** foram traduzidos do nosso inglês com Claude e, em parte, com um modelo Qwen local corrigido com Claude, pelo sentido
  e dentro do espaço disponível na tela. Também não foram revisados por completo por uma pessoa: correções são bem-vindas.
- **Agradecimentos a No-Check9467**, cujo [patch em inglês](https://github.com/No-Check9467/FabStyle-English)
  serviu como checklist do que precisava ser traduzido. Nenhum de seus textos ou imagens é utilizado.
- FabStyle é (c) 2011 KOEI TECMO GAMES. Este projeto não é afiliado a eles nem à Nintendo.

Nosso próprio runtime de recompilação estática, que um dia substituirá o emulador, está em desenvolvimento.
restyle-3d é licenciado sob MIT; o repositório não contém dados do jogo nem código gerado.
