# Saguas Client

Cliente DDNet personalizado, construído sobre o DDNet 20.2.1 (commit `176fc2f`).

## Recursos

- Tela inicial com wallpaper "Saguas Night", logo próprio e botões com arte.
- Aba **Saguas** nas configurações:
  - Previsão de input: Off, Fast, Best, Saiko, Delta, F, Cloud, Meow, Snow, Next;
  - Selo do client;
  - Twitch: conexão de canal, avatar, notificações com som e volume;
  - Estatísticas KoG: rank, pontos, dificuldades e top 10 parceiros;
  - Proporção de tela de 50% a 200%, com presets 4:3, 16:10, 16:9 e 21:9.
- Selo sempre ativo, exibido apenas no placar.
- Discord Rich Presence automático ao abrir o client.
- Loja Teedata integrada: Skins, Gameskins, Emoticons, Partículas e Entidades, com busca, preview, download e aplicar.
- Tradução para português do Brasil.

## Build (Windows, MinGW)

```sh
git submodule update --init --recursive
cmake -S . -B build -DDISCORD=ON
cmake --build build --target DDNet.exe
```

- Copie `discord_game_sdk.dll` para o mesmo diretório de `DDNet.exe`.
- Requer o toolchain C++20 usado pelo DDNet e as dependências de `ddnet-libs`.

## Licença

GPLv3, herdada do DDNet. Consulte `license.txt`. Créditos ao DDNet e ao Teedata.
