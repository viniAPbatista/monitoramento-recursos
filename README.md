<div align="center">

<img src="monitor-recursos.svg" width="96" alt="Ícone do Monitor de Recursos">

# Monitor de Recursos

**Veja o consumo do seu computador Linux de forma simples, visual e sem pesar na máquina.**

CPU · Memória RAM · GPU · Rede · Processos

[![Build](https://github.com/viniAPbatista/monitoramento-recursos/actions/workflows/build.yml/badge.svg)](https://github.com/viniAPbatista/monitoramento-recursos/actions/workflows/build.yml)
[![Licença: MIT](https://img.shields.io/badge/licen%C3%A7a-MIT-green.svg)](LICENSE)
![Linguagem: C](https://img.shields.io/badge/linguagem-C-blue.svg)
![Plataforma: Linux](https://img.shields.io/badge/plataforma-Linux-orange.svg)

<img src="docs/screenshot.png" alt="Captura de tela do Monitor de Recursos" width="900">

</div>

---

## Sumário

- [Objetivo](#objetivo)
- [Funcionalidades](#funcionalidades)
- [Como ler a tela](#como-ler-a-tela)
- [Instalação](#instalação)
- [Uso](#uso)
- [Desempenho: quanto o próprio app consome](#desempenho-quanto-o-próprio-app-consome)
- [Como funciona por dentro](#como-funciona-por-dentro)
- [Como o projeto foi desenvolvido](#como-o-projeto-foi-desenvolvido)
- [Privacidade e conexões de rede](#privacidade-e-conexões-de-rede)
- [Limitações conhecidas](#limitações-conhecidas)
- [Ideias para o futuro](#ideias-para-o-futuro)
- [Como contribuir](#como-contribuir)
- [Licença](#licença)

---

## Objetivo

No Linux, descobrir o que está consumindo os recursos do computador costuma exigir
comandos de terminal (`top`, `htop`, `free`, `nvidia-smi`, `ip`, `ping`…) ou monitores
gráficos cheios de abas, tabelas e números difíceis de interpretar. E muitos deles
**consomem uma fatia considerável do próprio recurso que estão medindo**.

O **Monitor de Recursos** nasceu para resolver isso com três princípios:

1. **Simples de entender.** Uma única tela, sem abas nem menus. Cada recurso aparece num cartão
   com um anel de porcentagem, um gráfico dos últimos 60 segundos e um estado em português
   ("Tranquilo", "Moderado", "Alto", "Muito alto").
2. **Extremamente visual.** Cores comunicam o estado antes de qualquer número:
   🟢 verde = tudo bem, 🟡 amarelo = atenção, 🔴 vermelho = alto.
3. **Extremamente leve.** O monitor não pode ser um dos programas que mais consomem.
   Ele usa **menos de 0,5% de um núcleo de CPU e cerca de 7 MB de RAM própria**.

O público-alvo é qualquer pessoa que use Linux no dia a dia, inclusive quem não é
especialista e só quer saber *"por que meu computador está lento?"*.

---

## Funcionalidades

### 🧠 Processador (CPU)
- Uso total em um anel grande, com cor e estado.
- Gráfico de área dos últimos 60 segundos.
- Barra vertical de uso **por núcleo**, para ver se um único núcleo está saturado.
- Quantidade de núcleos e **temperatura** (sensores `k10temp`, `coretemp`, `zenpower`,
  `cpu_thermal` ou `acpitz`). A temperatura fica vermelha a partir de 85 °C.

### 💾 Memória RAM
- Porcentagem em uso, quanto está em uso e quanto está **realmente disponível**
  (usa `MemAvailable`, que considera o cache que o kernel pode liberar, e não o enganoso "livre").
- Gráfico dos últimos 60 segundos.
- Barra de uso do **swap** (ou o aviso "Swap desativada").

### 🎮 Placa de vídeo (GPU)
- Lista **todas** as GPUs do sistema com nome amigável, por exemplo "Intel UHD Graphics 620"
  ou "AMD Radeon R5 M230", e uma etiqueta *integrada* ou *dedicada* em notebooks híbridos.
- **Uso em %** com anel e gráfico de 60 s:
  - Intel (`i915` e `xe`): medido pelo tempo que cada processo ocupou os motores da GPU.
  - AMD (`amdgpu`): pelo contador `gpu_busy_percent` do kernel, mais VRAM usada e total.
- Frequência atual comparada à máxima e temperatura, quando o driver informa.
- **GPUs dedicadas desligadas** (economia de energia em notebooks) aparecem como "off" e
  **não são acordadas** pelo monitor. Ler sensores de uma GPU suspensa a religaria e gastaria
  bateria, então o app primeiro consulta `power/runtime_status` e só lê o resto se ela já
  estiver ligada.

### 🌐 Rede
- Interface em uso, detectada pela **rota padrão** (Wi-Fi ou cabo), com troca automática.
- **Download e upload em tempo real**, em números grandes e num gráfico com escala automática.
- **Sinal do Wi-Fi** em barrinhas, porcentagem e dBm.
- **Latência**, **jitter** (variação da latência) e **perda de pacotes**, medidos continuamente.
- **Nota de qualidade da conexão**: Excelente, Boa, Regular, Ruim ou Offline.
- **Teste de velocidade** sob demanda: um botão mede a velocidade máxima real de download e
  upload da sua internet.

### 📋 Processos
- Os programas que mais consomem **CPU** ou **memória**. Clique nas abas para alternar.
- Processos com o mesmo nome são **agrupados**. Por exemplo, os vários processos de um navegador
  aparecem numa linha só (`Isolated Web Co ×6`), que é como o usuário pensa: "o navegador está
  pesado".
- Threads do kernel são agrupadas em "kernel (sistema)".
- O uso de CPU por processo é mostrado em % **da máquina inteira** (100% = todos os núcleos
  ocupados), o mesmo padrão do Monitor do Sistema do GNOME.

### 🪶 Transparência
- O rodapé mostra **quanto o próprio app está consumindo**, para você conferir que ele é leve.

---

## Como ler a tela

### Cores e estados

| Recurso | 🟢 Verde | 🟡 Amarelo | 🔴 Vermelho |
|---|---|---|---|
| CPU (total e por núcleo) | < 60% | 60–85% | ≥ 85% |
| Memória RAM | < 70% | 70–90% | ≥ 90% |
| Swap | < 50% | 50–80% | ≥ 80% |
| GPU | < 60% | 60–85% | ≥ 85% |
| Latência | < 60 ms | 60–120 ms | ≥ 120 ms |
| Jitter | < 10 ms | 10–30 ms | ≥ 30 ms |
| Perda de pacotes | < 1% | 1–5% | ≥ 5% |

O texto do estado segue os mesmos limites: abaixo da metade do limite amarelo é
**Tranquilo**, até o limite amarelo é **Moderado**, até o vermelho é **Alto** e acima é
**Muito alto**.

### Métricas de rede, em linguagem simples

- **Download / upload agora**: quanto a sua máquina está recebendo e enviando *neste momento*.
  Não é a velocidade máxima da internet, é o que está sendo usado.
- **Latência**: quanto tempo um "olá" leva para ir até a internet e voltar. Quanto menor,
  mais responsivos ficam jogos, chamadas de vídeo e sites.
- **Jitter**: o quanto a latência varia de uma medição para outra. Jitter alto causa
  chamadas de vídeo picotando e "lag" em jogos, mesmo com latência média boa.
- **Perda de pacotes**: porcentagem de tentativas que não tiveram resposta. Qualquer valor
  acima de 0% de forma constante indica problema (Wi-Fi fraco, roteador sobrecarregado etc.).
- **Qualidade**: uma nota de 0 a 100 calculada assim:

  ```
  nota = 100
       − min( max(latência − 20 ms, 0) × 0,35 ; 40 )
       − min( jitter × 1,0 ; 30 )
       − min( perda% × 4 ; 60 )
       − 10   (se o sinal do Wi-Fi estiver abaixo de 40%)

  ≥ 85 Excelente · ≥ 65 Boa · ≥ 40 Regular · < 40 Ruim
  ```

- **Testar velocidade**: baixa até 25 MB e envia 10 MB para os servidores da Cloudflare, por
  no máximo 12 segundos em cada sentido, e mostra a velocidade máxima obtida. Só roda quando
  você clica.

---

## Instalação

### 1. Dependências

São necessárias apenas as ferramentas de compilação C, o GTK 3 e o `curl` (usado só pelo teste
de velocidade).

| Distribuição | Comando |
|---|---|
| Debian, Ubuntu, Linux Mint, Pop!_OS | `sudo apt install build-essential pkg-config libgtk-3-dev curl` |
| Fedora | `sudo dnf install gcc make pkgconf-pkg-config gtk3-devel curl` |
| Arch, Manjaro | `sudo pacman -S --needed base-devel gtk3 curl` |
| openSUSE | `sudo zypper install gcc make pkg-config gtk3-devel curl` |

Os nomes da GPU vêm do banco `pci.ids` (pacote `pciutils` ou `hwdata`), que já vem instalado
na maioria das distribuições. Sem ele, o app mostra o fabricante e o código do dispositivo.

### 2. Baixar e compilar

```bash
git clone https://github.com/viniAPbatista/monitoramento-recursos.git
cd monitoramento-recursos
make
```

Isso gera o executável `monitor-recursos` (cerca de 60 KB) na própria pasta.

### 3. Instalar no menu de aplicativos (opcional)

```bash
make install
```

Instala **só para o seu usuário**, sem precisar de `sudo`:

| Arquivo | Destino |
|---|---|
| Programa | `~/.local/bin/monitor-recursos` |
| Atalho do menu | `~/.local/share/applications/monitor-recursos.desktop` |
| Ícone | `~/.local/share/icons/hicolor/scalable/apps/monitor-recursos.svg` |

Para instalar para todos os usuários do sistema: `sudo make install PREFIX=/usr/local`.

### Desinstalar

```bash
make uninstall          # ou: sudo make uninstall PREFIX=/usr/local
```

---

## Uso

- **Pelo menu:** aperte a tecla **Super**, digite "Monitor de Recursos" e clique no ícone.
  Para fixar na barra, clique com o botão direito no ícone aberto e escolha "Fixar no Dash"
  (ou "Adicionar aos favoritos", conforme o ambiente).
- **Pelo terminal:** `./monitor-recursos` (na pasta do projeto) ou `monitor-recursos`
  (depois do `make install`, se `~/.local/bin` estiver no seu `PATH`).

**Interações:**
- Clique em **CPU** ou **Memória** no cartão "Processos" para mudar a ordenação.
- Clique em **Testar velocidade** para medir a velocidade máxima da internet.
- Redimensione a janela: com espaço suficiente, o layout tem **duas colunas**; em janelas
  estreitas, vira **uma coluna com rolagem**.

---

## Desempenho: quanto o próprio app consome

Medição feita num notebook com Intel Core de 8 threads, GNOME em Wayland, com o app aberto e
atualizando todas as métricas:

| Métrica | Valor |
|---|---|
| CPU | ~0,38% de **um** núcleo (≈ 0,05% da CPU total) |
| RAM própria (anônima) | ~7 MB |
| RAM total (RSS) | ~40 MB, dos quais ~30 MB são bibliotecas do GTK compartilhadas com outros apps |
| Threads | 6 (criadas pelo GTK/GLib; o app em si só cria uma thread temporária no teste de velocidade) |
| Tamanho do executável | ~60 KB |

### Como medir você mesmo

```bash
./monitor-recursos & PID=$!
sleep 10; T1=$(awk '{print $14+$15}' /proc/$PID/stat)
sleep 60; T2=$(awk '{print $14+$15}' /proc/$PID/stat)
echo "CPU: $(echo "scale=2; ($T2-$T1)/60" | bc)% de um núcleo"
grep -E 'VmRSS|RssAnon' /proc/$PID/status
```

Toda contribuição que mexe no ciclo de atualização deve informar esses números antes e
depois (veja o [CONTRIBUTING.md](CONTRIBUTING.md)).

---

## Como funciona por dentro

### Tecnologias

- **C** (C11 com extensões GNU), por ser o caminho mais curto até o kernel e não ter runtime
  nem coletor de lixo.
- **GTK 3**, por estar presente em praticamente toda distribuição e funcionar em X11 e Wayland
  com decoração nativa da janela.
- **cairo**, para todo o desenho da interface.
- **Nenhuma outra dependência.** O `curl` é chamado como programa externo apenas no teste de
  velocidade, sob demanda.

### Fontes de dados

Tudo vem direto do kernel, sem executar comandos periódicos:

| Métrica | Fonte |
|---|---|
| CPU total e por núcleo | `/proc/stat` |
| Temperatura da CPU | `/sys/class/hwmon/hwmon*/temp1_input` |
| Memória e swap | `/proc/meminfo` (`MemTotal`, `MemAvailable`, `SwapTotal`, `SwapFree`) |
| Interface de rede ativa | `/proc/net/route` (rota padrão de menor métrica) |
| Bytes recebidos/enviados | `/sys/class/net/<iface>/statistics/{rx,tx}_bytes` |
| Sinal do Wi-Fi | `/proc/net/wireless` |
| Latência, jitter, perda | `connect()` TCP não bloqueante para `1.1.1.1:443` a cada 2 s |
| GPUs | `/sys/class/drm/card*/device` (driver, fabricante, estado de energia) |
| Nome da GPU | `/usr/share/misc/pci.ids` ou `/usr/share/hwdata/pci.ids` (lido uma vez) |
| Uso de GPU Intel | `/proc/<pid>/fdinfo/<fd>` dos clientes DRM (`drm-engine-*`, `drm-cycles-*`) |
| Uso e VRAM de GPU AMD | `gpu_busy_percent`, `mem_info_vram_used`, `mem_info_vram_total` |
| Processos | `/proc/<pid>/stat` |
| Consumo do próprio app | `/proc/self/stat`, `/proc/self/statm` |

### Ciclo de atualização

Um único timer de 1 segundo (`g_timeout_add_seconds`, que o GLib alinha com outros timers
para acordar a CPU menos vezes) faz tudo:

```
a cada 1 s   → CPU, RAM, GPU, rede, redesenho da janela
a cada 2 s   → varredura de processos, sonda de latência
a cada 5 s   → reavalia a interface de rede, consumo do próprio app
a cada 10 s  → redescobre quais processos estão usando a GPU
sob demanda  → teste de velocidade (thread separada + curl)
```

### Técnicas de economia

- **Descritores mantidos abertos + `pread()`.** `/proc/stat`, `/proc/meminfo`, os contadores
  de rede e os sensores são abertos uma vez; a cada leitura basta um `pread()` no início do
  arquivo, sem `open()`/`close()` repetidos.
- **Sem `fork`/`exec` periódico.** Nenhum `ps`, `ping`, `ip` ou `nvidia-smi` é executado a cada
  ciclo.
- **Latência sem root e sem thread.** Em vez de ICMP (que exige privilégios), o app abre uma
  conexão TCP não bloqueante e mede o tempo até o *handshake* completar. O GLib avisa quando o
  socket fica pronto (`g_unix_fd_add`), então nada fica bloqueado esperando.
- **Processos com uma leitura cada.** De `/proc/<pid>/stat` saem nome, tempo de CPU, horário de
  início e memória. Como o `/proc` lista os PIDs em ordem crescente, casar a amostra atual com a
  anterior é um *merge* linear, sem tabela hash. O horário de início evita confundir um PID
  reaproveitado com o processo antigo.
- **Agrupamento por nome** com uma pequena tabela hash (FNV-1a, endereçamento aberto) que é
  "zerada" trocando um contador de geração, sem `memset` a cada varredura.
- **GPU Intel via `fdinfo` em duas velocidades.** Descobrir quem tem `/dev/dri/*` aberto exige
  um `readlink` por descritor de cada processo, o que é caro, então isso só roda a cada 10 s. A
  cada segundo, apenas os poucos arquivos `fdinfo` já conhecidos são relidos (abertos uma vez,
  lidos com `pread`).
- **Um único widget.** A interface inteira é uma `GtkDrawingArea` desenhada com cairo. Não há
  árvore de widgets, CSS nem relayout a cada atualização.
- **Não acorda hardware dormindo.** GPUs suspensas não são tocadas, e a frequência da GPU Intel
  só é lida quando ela está em uso.

### Organização do código

Todo o app está em **um único arquivo**, `monitor.c` (~1100 linhas), dividido em seções:

| Seção | Responsabilidade |
|---|---|
| Configuração (`#define`) | Intervalos, tamanhos de histórico, alvo da latência, URLs do teste e medidas do layout |
| Tipos e estado global `S` | Todo o estado do app numa única struct estática |
| `read_cpu`, `find_temp_sensor` | CPU e temperatura |
| `read_mem` | Memória e swap |
| `pci_name`, `find_gpus`, `read_gpus` | Detecção e leitura das GPUs |
| `drm_discover`, `drm_sample`, `drm_parse` | Uso de GPU Intel via `fdinfo` |
| `scan_procs`, `sort_groups` | Lista de processos agrupada |
| `detect_iface`, `read_net` | Interface, tráfego e sinal do Wi-Fi |
| `probe_start`, `probe_cb`, `probe_stats` | Latência, jitter e perda |
| `st_thread`, `run_speed`, `st_apply` | Teste de velocidade (thread + `curl`) |
| `tick` | Ciclo de 1 segundo que coordena tudo |
| `draw_cpu`, `draw_ram`, `draw_gpu`, `draw_net`, `draw_proc` | Um cartão cada |
| `layout`, `on_draw`, `on_alloc`, `on_click` | Layout responsivo e interação |
| `main` | Inicialização |

Outros arquivos:

| Arquivo | Para que serve |
|---|---|
| `Makefile` | Compilar, instalar e desinstalar |
| `monitor-recursos.desktop` | Atalho do menu de aplicativos |
| `monitor-recursos.svg` | Ícone do app |
| `docs/screenshot.png` | Captura usada neste README |
| `.github/workflows/build.yml` | CI: compila com `-Werror` a cada push e pull request |

---

## Como o projeto foi desenvolvido

O projeto começou de uma dificuldade real: acompanhar o consumo de recursos no Linux de forma
simples. Os requisitos iniciais eram **CPU, RAM e qualidade de rede, com interface gráfica,
extremamente visual e extremamente leve**. Abaixo, a história das principais decisões.

### Etapa 1: escolha da tecnologia

A exigência de leveza descartou de cara Electron, navegadores embutidos e linguagens com
runtime pesado (Python, Java, Node). As alternativas reais eram:

- **Xlib puro**: o mais leve possível, mas não funciona nativamente em Wayland (padrão do GNOME
  atual) e exigiria reimplementar texto, janela e HiDPI.
- **GTK 4**: moderno, mas os pacotes de desenvolvimento não estavam instalados no ambiente
  (Debian 13), está presente em menos distribuições antigas e usa renderização via GPU, o que é
  desnecessário para um redesenho por segundo.
- **GTK 3 + cairo**: disponível em todas as distros, funciona em X11 e Wayland, e permite
  desenhar tudo numa única área com custo mínimo. **Foi a escolha.**

### Etapa 2: primeira versão (CPU, RAM e rede)

- CPU e RAM vêm de `/proc/stat` e `/proc/meminfo`, com os arquivos mantidos abertos.
- Para a rede, a questão era o que significa "qualidade". O projeto separou três coisas:
  1. **Uso atual** (bytes por segundo da interface): grátis, vem do `/sys`.
  2. **Qualidade da conexão** (latência, jitter, perda): medida continuamente com um custo
     ínfimo, via conexões TCP rápidas.
  3. **Velocidade máxima** (o "speedtest"): exige transferir dezenas de megabytes, então virou
     um **botão sob demanda**. Rodar isso periodicamente gastaria dados e banda do usuário.
- Antes de implementar o teste de velocidade, o comportamento do `curl` foi verificado na
  prática: ele continua informando a velocidade mesmo quando atinge o tempo limite
  (`--max-time`), e o endpoint da Cloudflare recusa pedidos maiores que um certo tamanho (por
  isso 25 MB).
- Uma ferramenta de captura da interface (renderizando o desenho num arquivo PNG) foi usada
  para conferir o visual a cada mudança.

**Primeiro bug encontrado:** o ícone do sinal do Wi-Fi não aparecia. A causa era que o
`gtk_init()` ativa o idioma do sistema (pt-BR), em que o separador decimal é a vírgula, e o
`sscanf("%f")` deixava de ler números como `54.` do `/proc/net/wireless`. A correção foi usar
`g_ascii_strtod()`, que não depende do idioma.

**Medição:** ~0,37% de um núcleo e ~6,5 MB de RAM própria.

### Etapa 3: GPU

O notebook de desenvolvimento é um caso difícil e comum: **GPU híbrida**, com uma Intel UHD 620
integrada (driver `i915`) e uma AMD Radeon R5 M230 dedicada (driver antigo `radeon`), esta
normalmente **desligada** pelo gerenciamento de energia.

- **Não acordar a GPU dedicada.** Ler qualquer sensor de uma GPU suspensa faz o kernel
  religá-la, o que gasta bateria só para mostrar um número. O app consulta primeiro
  `power/runtime_status` (leitura que não acorda nada) e, se a placa estiver `suspended`, mostra
  "off". Isso foi verificado: depois de rodar o app, a placa continuou suspensa.
- **Medir o uso da Intel, primeira tentativa (descartada).** A primeira abordagem usou o
  contador de repouso RC6 (`rc6_residency_ms`): uso = 100% − tempo em repouso. O resultado
  marcava ~76–87% com o computador ocioso. Investigando, ficou claro que **"fora do repouso" não
  é "trabalhando"**: o compositor da tela mantém a GPU acordada sem carga real.
- **Segunda tentativa (adotada).** Foi usada a mesma técnica do `nvtop`: cada processo que usa a
  GPU expõe em `/proc/<pid>/fdinfo/<fd>` quantos nanossegundos ocupou cada motor (render, cópia,
  vídeo…). Somando os deltas de todos os clientes e pegando o motor mais ocupado, o uso passou a
  refletir a realidade (~28–37% com um vídeo no navegador). A interface PMU do `i915` daria o
  mesmo dado, mas exige privilégios (`perf_event_paranoid`).
- **AMD moderna (`amdgpu`)** expõe `gpu_busy_percent` diretamente, então foi suportada de forma
  simples. O suporte ao `xe` (novo driver Intel) usa ciclos em vez de nanossegundos e também foi
  incluído.

### Etapa 4: processos

- Uma varredura de `/proc` a cada 2 s, com uma única leitura por processo.
- **Agrupamento por nome**: navegadores modernos abrem dezenas de processos, e listar um por um
  não ajuda ninguém a entender o que está pesando.
- Threads do kernel (sem memória própria) viram um grupo só, para não poluir a lista com
  `kworker/3:1`, `kworker/5:2` etc.

### Etapa 5: layout, instalação e acabamento

- Com cinco cartões, uma coluna ficou alta demais para telas de notebook. O layout passou a ter
  **duas colunas** quando há espaço e **uma coluna com rolagem** quando a janela é estreita.
- Um bug visual (uma linha solta ligando o título da GPU ao anel) vinha do cairo continuando o
  traço a partir do último texto. Foi corrigido iniciando um novo caminho antes de cada anel.
- O texto de estado ("Alto") e a cor (verde) às vezes discordavam, porque usavam limites
  diferentes. Agora os dois usam os mesmos limites.
- Foram criados o `make install` (sem `sudo`), o atalho `.desktop` e um **ícone próprio**.

**Medição final:** ~0,38% de um núcleo e ~7 MB de RAM própria. Ou seja, adicionar GPU e
processos praticamente não aumentou o custo.

---

## Privacidade e conexões de rede

O app **não coleta, não envia e não guarda** nenhum dado seu. As únicas conexões de rede que
ele faz são:

| Conexão | Quando | O que envia |
|---|---|---|
| TCP para `1.1.1.1:443` (Cloudflare) | A cada 2 s, enquanto o app está aberto | Apenas o *handshake* TCP, que é fechado em seguida. Nenhum dado. |
| `speed.cloudflare.com` | **Só quando você clica** em "Testar velocidade" | Baixa até 25 MB e envia 10 MB de zeros |

Os dois alvos podem ser trocados nas constantes `PROBE_IP`, `PROBE_PORT`, `ST_DOWN_URL` e
`ST_UP_URL` no topo do `monitor.c`.

---

## Limitações conhecidas

- **NVIDIA com driver proprietário:** o driver não expõe o uso pelo `/sys`. A placa aparece,
  mas sem a porcentagem (obter esse dado exigiria `nvidia-smi` ou NVML).
- **Driver `radeon` (AMD antigas) e `nouveau`:** não informam a % de uso; o app mostra só
  temperatura e frequência quando a placa está ligada.
- **Uso de GPU Intel por processos de outros usuários** (ex.: root) não é contabilizado, porque
  o `fdinfo` deles não é legível sem privilégios. Em sessões desktop comuns isso não afeta o
  resultado.
- **Memória dos grupos de processos** soma o RSS de cada processo, incluindo páginas
  compartilhadas entre eles, então programas com muitos processos aparecem com um valor um pouco
  acima do real. O valor exato (PSS) exigiria ler `smaps_rollup` de cada processo, que é bem mais
  caro.
- **Nomes de processos** têm no máximo 15 caracteres (limite do kernel), por isso alguns
  aparecem cortados, como `Isolated Servic`.
- **Latência só em IPv4**, medida até a Cloudflare, e não até o seu roteador.
- **Interface só em português** por enquanto.

---

## Ideias para o futuro

Contribuições são muito bem-vindas nestes itens (abra uma *issue* antes para alinhar):

- [ ] Uso de **disco** (leitura/escrita por segundo e espaço livre)
- [ ] **Bateria** (carga, consumo em watts, tempo restante)
- [ ] Suporte a **NVIDIA** via NVML carregada sob demanda (`dlopen`), sem dependência fixa
- [ ] Coluna de **GPU por processo** na lista de processos (o dado já é coletado para Intel)
- [ ] **Encerrar processo** a partir da lista (com confirmação)
- [ ] **Tradução** (inglês, espanhol) via gettext
- [ ] **Tema claro** seguindo a preferência do sistema
- [ ] Ícone na **bandeja/área de notificação** com mini-gráfico
- [ ] Empacotamento: **Flatpak**, `.deb`, `.rpm` e AUR
- [ ] Latência também até o **gateway local**, para separar "problema no Wi-Fi" de
      "problema na internet"
- [ ] Intervalo de atualização configurável

---

## Como contribuir

Qualquer pessoa pode contribuir: com código, testes em outros hardwares, relatos de bugs,
ideias de interface ou documentação.

**Resumo das regras** (o guia completo está em [CONTRIBUTING.md](CONTRIBUTING.md)):

1. **Leveza é requisito, não detalhe.** Nenhuma mudança pode aumentar de forma relevante o
   consumo de CPU ou memória do app. Mudanças no ciclo de atualização devem trazer medições de
   antes e depois.
2. **Sem novas dependências** sem discussão prévia numa *issue*.
3. **Abra uma *issue* antes** de funcionalidades grandes.
4. **Uma mudança por pull request**, com branch própria (`feat/…`, `fix/…`, `docs/…`).
5. **Compila sem avisos:** `make CFLAGS="-O2 -Wall -Wextra -Werror"`.
6. **Teste na prática** e anexe uma captura de tela se a interface mudou.
7. **Commits no padrão** [Conventional Commits](https://www.conventionalcommits.org/pt-br/),
   em português: `feat: adiciona uso de disco`.
8. **Respeito acima de tudo** nas discussões.

---

## Licença

Distribuído sob a licença **MIT**. Veja o arquivo [LICENSE](LICENSE). Você pode usar, copiar,
modificar e redistribuir livremente, inclusive para fins comerciais, desde que mantenha o aviso
de copyright.
