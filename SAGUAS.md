# Saguas Client

Cliente DDNet personalizado, construído sobre o DDNet 20.3.

As opções ficam em **Configurações → Saguas**, divididas em quatro categorias.

## Jogo

- **Inputs:** previsão de input nos modos Input Saguas, SG1, SG2 e SG3, com ajustes para o seu tee e para os outros.
- **AntiPing:** AntiPing melhorado, que esconde os pulos dos outros tees, e opção de mostrar a posição real do servidor enquanto você está congelado.
- **Gores:** com a pistola na mão, o clique bate com o martelo e o gancho volta para a pistola, voto "não" automático em troca de mapa e troca de nome perto da chegada.

## Aparência

- **HUD:** progresso do mapa em porcentagem e nomes de quem está te observando.
- **Tela:** proporção de 50% a 200%, com predefinições 5:4, 4:3, 16:10, 16:9 e 21:9 (calculadas para monitor 16:9), opção (desligada de fábrica) de tela cheia sempre na resolução e nos Hz do monitor para um Alt+Tab mais rápido, e modo desempenho sem partículas e efeitos.
- **Foco:** esconde HUD, chat, placar, efeitos e outros elementos com uma tecla.
- **Selo:** selo do client no placar e no nome dos jogadores.

## Comunidade

- **Voz:** chat de voz por salas, com tecla para falar ou ativação por voz.
- **Música:** player que mostra e controla a música que está tocando no Windows. Dá para compartilhar a música com outros usuários do client.
- **Tradução:** traduz as mensagens recebidas e, se quiser, as suas antes de enviar.
- **Alertas:** avisos quando o jogo está em segundo plano e resposta automática quando você está ausente. Também mostra no chat as novidades enviadas pela equipe do Saguas, e dá para desligar.
- **Twitch:** canal, avatar e notificações do chat com som. Se quiser, avisa no chat geral do servidor enquanto você está ao vivo, com o link do canal.

## Perfil

- **Conquistas:** login com Discord, conquistas e cargos no servidor do Discord.
- **KoG:** estatísticas de jogadores no DDNet e no KoG.
- **Mapas:** histórico e recordes pessoais por mapa.
- **Atualizações:** o client procura versões novas nas Releases do GitHub, baixa em segundo plano no menu e troca os arquivos; a versão nova abre no próximo início. Dá para desligar em Perfil → Créditos.

## Outros recursos

- Tela inicial, logo e menus próprios.
- Número de usuários do Saguas em cada servidor, na lista de servidores.
- Discord Rich Presence.
- Loja Teedata integrada para baixar e aplicar skins e outros visuais.
- Tradução para português do Brasil.

## Serviços externos

Alguns recursos usam a internet além do servidor do jogo:

- Voz, música compartilhada e lista de usuários do Saguas passam por servidores MQTT públicos.
- A tradução envia o texto das mensagens ao Google ou, se ele recusar, ao servidor do Saguas.
- Durante o jogo, o client pergunta ao servidor do Saguas uma vez por minuto se há novidades.

As opções de cada um ficam nas páginas acima.

## Build (Windows, MinGW)

```sh
git clone --recursive https://github.com/s4guadin/saguas-client
cd saguas-client
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DDISCORD=ON -DPREFER_BUNDLED_LIBS=ON
cmake --build build --target DDNet.exe
```

- `discord_game_sdk.dll` precisa estar no mesmo diretório de `DDNet.exe`.
- Requer um toolchain com C++20 e as dependências de `ddnet-libs`.

## Licença

GPLv3, herdada do DDNet. Consulte `license.txt`. Créditos ao DDNet e ao Teedata.
