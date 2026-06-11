# Predaduelo

Predaduelo é um jogo educativo embarcado construído com ESP32 que utiliza tecnologia NFC para ensinar ecologia por meio da gamificação. O dispositivo desafia o jogador a identificar o predador correto de cada presa utilizando cartões NFC físicos dentro de um limite de tempo, com dois níveis de dificuldade e mecânicas de aprendizado progressivo.

---

## Como jogar

A cada rodada, uma presa aparece na tela do display. O jogador deve aproximar a carta NFC do predador correto daquele animal no leitor antes que o tempo se esgote. Cada acerto soma 10 pontos ao placar. O jogador inicia a partida com 3 vidas, indicadas pelos LEDs do dispositivo, e a sessão se encerra quando todas as vidas são perdidas.

O tempo de resposta disponível diminui progressivamente conforme a pontuação aumenta, reduzindo 500ms a cada 125 pontos até o mínimo de 2 segundos.

---

## Níveis de dificuldade

O jogo oferece dois níveis de dificuldade, selecionados pelo jogador antes do início da partida.

**Modo fácil** — voltado para o público infantil, apresenta relações simples com tempo de resposta generoso.

**Modo difícil** — indicado para jogadores com conhecimento prévio sobre ecologia, introduz três camadas adicionais de complexidade:

**Eventos Ambientais** — a cada rodada, um evento é sorteado entre Noite, Inundação, Seca e Padrão. No evento Noite, apenas predadores noturnos são aceitos. No evento Inundação, apenas predadores aquáticos são válidos. No evento Seca, apenas predadores terrestres são aceitos. No evento Padrão, qualquer predador correto é válido.

**Solo ou Bando** — predadores solitários exigem apenas um scan da carta. Predadores que caçam em bando exigem três scans consecutivos dentro do tempo limite, valendo 30 pontos em vez de 10.

**Efeito Veneno** — ao errar uma rodada envolvendo uma presa venenosa, o jogador recebe um status negativo por 2 rodadas que reduz o tempo de resposta à metade.

---

## Hardware

| Componente | Pino no ESP32 |
|---|---|
| Display TFT ILI9341 (CS) | GPIO 15 |
| Display TFT ILI9341 (DC) | GPIO 2 |
| Display TFT ILI9341 (RST) | GPIO 4 |
| Leitor NFC PN532 (SDA) | GPIO 21 |
| Leitor NFC PN532 (SCL) | GPIO 22 |
| Buzzer passivo | GPIO 27 |
| LED de vida 1 | GPIO 33 |
| LED de vida 2 | GPIO 25 |
| LED de vida 3 | GPIO 26 |
| Botão azul | GPIO 13 |
| Botão vermelho | GPIO 14 |

O leitor PN532 opera em modo I2C. O display TFT utiliza o barramento SPI. Os LEDs são protegidos por resistores de 1kΩ. Os botões operam com pull-up interno habilitado via software.

---

## Controles

| Botão | Ação |
|---|---|
| Azul (curto) | Iniciar partida |
| Azul (3 segundos) | Deep sleep |
| Vermelho (curto) | Alternar dificuldade |
| Vermelho (1 segundo, no menu) | Exibir high scores |
| Qualquer botão (game over) | Voltar ao menu |

---

## Notificações durante a rodada

O ícone `!` indica uma dica disponível sobre a presa atual, exibida após um erro no modo fácil. O ícone `?` indica uma curiosidade disponível sobre o predador escaneado. Pressionar qualquer botão abre o card correspondente. O timer é pausado durante a leitura e retomado ao fechar.

---

## Sistema de arquivos

Todo o conteúdo do Predaduelo, incluindo imagens, dados dos animais e configurações, é armazenado no sistema de arquivos LittleFS na memória flash do ESP32.

```
/predaduelo/
├── config.json
├── scores.json
├── ui/
│   ├── start_screen.jpg
│   ├── fact.jpg
│   └── game_over.jpg
├── eventos/
├── predadores/
└── presas/
```

O arquivo `config.json` centraliza a configuração do jogo, mapeando os identificadores NFC dos predadores, os identificadores das presas e os eventos disponíveis. Os dados de cada predador ficam em arquivos `.json` individuais no diretório `predadores/`, contendo nome, eventos compatíveis, mecânica de caça, descrição geral e curiosidades. Cada presa possui seu próprio arquivo em `presas/`, com nome, eventos compatíveis, predadores válidos, dicas comportamentais e indicador de veneno. As pontuações são persistidas em `scores.json`, que armazena os três melhores resultados registrados no dispositivo.

### config.json

```json
{
  "tutorial": "<uuid-da-carta-tutorial>",
  "predators": [
    { "uuid": "AA:BB:CC:DD", "fileId": "lobo-cinzento" }
  ],
  "preys": [
    { "id": 0, "fileId": "cobra" }
  ],
  "events": [
    { "name": "seca", "background": "seca.jpg" }
  ]
}
```

### predadores/lobo-cinzento.json

```json
{
  "name": "Lobo-cinzento",
  "events": ["noite", "seca"],
  "hunt": "bando",
  "overview": "Caçador de resistência e estratégia...",
  "curiosities": ["Curiosidade 1"]
}
```

O campo `hunt` aceita `"solo"` ou `"bando"`.

### presas/cobra.json

```json
{
  "name": "Cobra",
  "events": ["noite", "seca"],
  "predators": [
        "Cobra-real",
        "Crocodilo-do-nilo",
        "Aranha-golias"
    ],
  "tips": ["Dica sobre a cobra"],
  "poison": true
}
```

O campo `poison: true` ativa o efeito de presa peçonhenta.

---

## Tutorial

Aproximar a carta de UUID configurado como `tutorial` no `config.json` durante o menu abre um guia interativo de 8 páginas navegável pelos botões. Aproximar qualquer outra carta válida no menu exibe a ficha de descrição do predador correspondente.

---

## Dependências

```
LittleFS
ArduinoJson
Adafruit_PN532
Adafruit_GFX
Adafruit_ILI9341
TJpg_Decoder
PNGdec
```

## Contribuições

Se você tiver alguma sugestão de melhoria, ideia nova ou perceber algo que pode ser ajustado:

    1.Faça um fork do repositório

    2.Crie uma nova branch: git checkout -b feature

    3.Faça um commit: git commit -m 'feat: new feature'

    4.Faça o push para a branch : git push origin feature

    5.Abra um pull request