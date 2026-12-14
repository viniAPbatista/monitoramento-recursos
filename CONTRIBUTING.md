# Guia de contribuição

Obrigado pelo interesse em contribuir com o **Monitor de Recursos**! Este guia explica como
propor mudanças de um jeito que mantenha o projeto **simples, visual e extremamente leve**.

## Sumário

- [Princípios do projeto](#princípios-do-projeto)
- [Formas de contribuir](#formas-de-contribuir)
- [Antes de começar](#antes-de-começar)
- [Preparando o ambiente](#preparando-o-ambiente)
- [Fluxo de trabalho](#fluxo-de-trabalho)
- [Regras de desempenho](#regras-de-desempenho)
- [Padrão de código](#padrão-de-código)
- [Padrão de interface](#padrão-de-interface)
- [Mensagens de commit](#mensagens-de-commit)
- [Checklist do pull request](#checklist-do-pull-request)
- [Como relatar um bug](#como-relatar-um-bug)
- [Como sugerir uma funcionalidade](#como-sugerir-uma-funcionalidade)
- [Revisão e aprovação](#revisão-e-aprovação)
- [Código de conduta](#código-de-conduta)

---

## Princípios do projeto

Toda contribuição é avaliada com base nestes princípios, nesta ordem:

1. **Leve.** O monitor não pode estar entre os programas que mais consomem. Meta: menos de
   **0,5% de um núcleo** e menos de **10 MB de RAM própria** (`RssAnon`).
2. **Simples de entender.** Quem não é especialista deve entender a tela em segundos. Prefira
   cores, anéis e frases curtas a tabelas e siglas.
3. **Correto.** Um número errado é pior que nenhum número. Se não dá para medir com precisão,
   diga isso na interface (como já acontece com GPUs NVIDIA).
4. **Respeitoso com o sistema.** Não acordar hardware em repouso, não fazer conexões de rede sem
   necessidade, não exigir root.

---

## Formas de contribuir

Não é preciso programar para ajudar:

- 🐛 **Relatar bugs**, principalmente em hardwares e distribuições diferentes.
- 🧪 **Testar em outro hardware** (GPUs AMD/NVIDIA, CPUs com muitos núcleos, distros diferentes)
  e contar o resultado numa *issue*.
- 💡 **Sugerir melhorias** de interface ou novas métricas.
- 📝 **Melhorar a documentação** (README, este guia, comentários no código).
- 🌍 **Traduzir** (quando o suporte a idiomas existir).
- 💻 **Programar** funcionalidades da lista "Ideias para o futuro" do README ou corrigir bugs
  abertos.

---

## Antes de começar

- **Procure nas *issues*** se o assunto já está sendo discutido.
- **Para funcionalidades novas ou mudanças grandes, abra uma *issue* primeiro** e espere um
  retorno antes de escrever o código. Isso evita que você invista tempo em algo que não vai
  entrar no projeto (por exemplo, por pesar demais).
- **Correções pequenas** (erros de digitação, bugs óbvios com correção curta) podem ir direto
  para um pull request.
- Se quiser trabalhar numa *issue* existente, **comente nela** para ninguém fazer o mesmo
  trabalho em paralelo.

---

## Preparando o ambiente

1. Faça um **fork** do repositório no GitHub.
2. Clone o seu fork:
   ```bash
   git clone https://github.com/SEU-USUARIO/monitoramento-recursos.git
   cd monitoramento-recursos
   git remote add upstream https://github.com/viniAPbatista/monitoramento-recursos.git
   ```
3. Instale as dependências (veja a tabela por distribuição no [README](README.md#instalação)).
4. Compile e rode:
   ```bash
   make && ./monitor-recursos
   ```

---

## Fluxo de trabalho

1. **Atualize** sua `main` com o repositório original:
   ```bash
   git checkout main
   git pull upstream main
   ```
2. **Crie uma branch** com um prefixo que descreva o tipo da mudança:

   | Prefixo | Uso | Exemplo |
   |---|---|---|
   | `feat/` | Funcionalidade nova | `feat/uso-de-disco` |
   | `fix/` | Correção de bug | `fix/wifi-sem-sinal` |
   | `perf/` | Melhoria de desempenho | `perf/scan-processos` |
   | `docs/` | Só documentação | `docs/instalacao-fedora` |
   | `refactor/` | Reorganização sem mudar comportamento | `refactor/separa-gpu` |
   | `ci/` | Integração contínua e build | `ci/build-fedora` |

3. **Faça a mudança**, com commits pequenos e com mensagens claras.
4. **Compile sem avisos:**
   ```bash
   make clean && make CFLAGS="-O2 -Wall -Wextra -Werror"
   ```
5. **Teste na prática** (veja o [checklist](#checklist-do-pull-request)).
6. **Envie** a branch para o seu fork e abra um **pull request** para a `main` do repositório
   original, preenchendo o modelo.

**Regras:**
- **Uma mudança por pull request.** Não misture uma funcionalidade nova com uma refatoração ou
  com correções não relacionadas.
- **Nunca faça commit direto na `main`.**
- **Não inclua o executável** (`monitor-recursos`) nem arquivos gerados no commit. O
  `.gitignore` já cuida disso.

---

## Regras de desempenho

Esta é a parte mais importante do guia. **Pull requests que piorem o desempenho de forma
relevante não serão aceitos**, mesmo que a funcionalidade seja boa.

### O que fazer

- **Leia do kernel** (`/proc`, `/sys`) em vez de executar programas.
- **Mantenha arquivos abertos** e use `pread(fd, buf, n, 0)` para reler (veja as funções
  `rd()` e `rd_u64()`).
- **Escolha o intervalo certo.** Nem tudo precisa ser lido a cada segundo. Use o contador
  `S.tick` no `tick()` para rodar algo a cada N segundos.
- **Evite alocação de memória no ciclo.** Prefira buffers estáticos ou alocados uma vez.
- **Separe o caro do barato.** Se descobrir algo é caro (como listar descritores de arquivos),
  descubra raramente e releia com frequência só o necessário. Esse é o padrão de
  `drm_discover()` e `drm_sample()`.

### O que não fazer

- ❌ Executar comandos externos periodicamente (`popen`, `system`, `g_spawn` dentro do `tick()`).
  A única exceção aceita é algo disparado **pelo usuário**, como o teste de velocidade.
- ❌ Criar threads permanentes ou laços de espera ativa (*busy wait*).
- ❌ Fazer requisições de rede periódicas além da sonda de latência já existente.
- ❌ Ler sensores de hardware que esteja em repouso (consulte `power/runtime_status` antes).
- ❌ Adicionar bibliotecas novas sem discussão prévia numa *issue*.
- ❌ Usar widgets GTK para cada elemento da tela. A interface é desenhada com cairo numa única
  área.

### Como medir

Se a sua mudança mexe em qualquer coisa chamada pelo `tick()`, **inclua no pull request** as
medições de antes e depois, feitas com o script abaixo (rode cada versão por pelo menos 60 s):

```bash
./monitor-recursos & PID=$!
sleep 10; T1=$(awk '{print $14+$15}' /proc/$PID/stat)
sleep 60; T2=$(awk '{print $14+$15}' /proc/$PID/stat)
echo "CPU: $(echo "scale=2; ($T2-$T1)/60" | bc)% de um núcleo"
grep -E 'VmRSS|RssAnon' /proc/$PID/status
kill $PID
```

Informe também o hardware usado (CPU, quantidade de núcleos e GPU).

---

## Padrão de código

- **Linguagem:** C (C11 com extensões GNU), compilando com GCC e Clang **sem avisos** em
  `-Wall -Wextra`.
- **Indentação:** 4 espaços, sem tabs. Chaves na mesma linha (estilo K&R).
- **Linhas:** até ~110 colunas.
- **Nomes:** `snake_case` para funções e variáveis; `MAIUSCULAS` para `#define`. Funções de
  leitura começam com `read_`, de desenho com `draw_`.
- **Estado:** fica na struct global `S`. Novos campos devem ser agrupados com os do mesmo
  recurso e comentados.
- **Funções `static`:** tudo é `static`, já que o projeto tem um único arquivo de código.
- **Comentários em português**, explicando o **porquê**, não o óbvio. Exemplo bom:
  `/* GPU em suspensão: não tocar em nada que a acorde */`.
- **Números lidos do kernel:** nunca use `sscanf("%f")` ou `strtod()` para números com casas
  decimais, porque dependem do idioma do sistema (em pt-BR o decimal é vírgula). Use
  `g_ascii_strtod()`. Para inteiros, `strtoull()` e `sscanf("%llu")` são seguros.
- **Texto da interface:** precisa ser UTF-8 válido. Dados vindos do sistema, como nomes de
  processos, devem ser sanitizados antes de desenhar.
- **Robustez:** todo arquivo de `/proc` e `/sys` pode não existir, sumir ou falhar na leitura
  (processos terminam, hardware muda). Trate o erro e siga em frente. O app nunca deve travar ou
  fechar por causa disso.
- **Organização:** o projeto é um arquivo só por enquanto. Se uma funcionalidade nova for
  grande, proponha na *issue* separá-la num arquivo próprio.

---

## Padrão de interface

- **Cores:** use as constantes já definidas (`GREEN`, `YELLOW`, `RED`, `CYAN`, `PURPLE`,
  `ORANGE`, `DIM`, `TXT`). Verde, amarelo e vermelho indicam **estado**; ciano e roxo indicam
  **direção** (download e upload). Não introduza cores novas sem motivo.
- **Estados:** use `level_col()` e `level_txt()` com os mesmos limites, para cor e texto
  concordarem.
- **Textos:** em português do Brasil, curtos e sem jargão. Prefira "Desligada — economizando
  energia" a "D3cold".
- **Cartões:** cada recurso é um cartão (`card()`) com título em 15 pt negrito. Siga o padrão de
  anel + gráfico de 60 s quando fizer sentido.
- **Layout:** teste nas **duas** larguras: janela larga (duas colunas) e estreita (uma coluna
  com rolagem). Se o cartão novo mudar a altura do layout, atualize a função `layout()`.
- **Capturas:** mudanças visuais precisam de captura de tela no pull request.

---

## Mensagens de commit

Use [Conventional Commits](https://www.conventionalcommits.org/pt-br/), em português, no
imperativo:

```
<tipo>: <resumo curto em minúsculas>

<corpo opcional explicando o porquê da mudança>
```

| Tipo | Quando usar |
|---|---|
| `feat` | Funcionalidade nova |
| `fix` | Correção de bug |
| `perf` | Melhora de desempenho |
| `refactor` | Mudança interna sem alterar o comportamento |
| `docs` | Documentação |
| `style` | Formatação, sem mudança de lógica |
| `ci` | Build e integração contínua |
| `chore` | Tarefas gerais (ícone, `.gitignore` etc.) |

Exemplos:

```
feat: adiciona cartão de uso de disco
fix: corrige leitura do sinal do Wi-Fi com locale pt-BR
perf: reduz a varredura de processos para a cada 3 s
docs: adiciona instruções de instalação no Fedora
```

---

## Checklist do pull request

Antes de abrir o pull request, confirme:

- [ ] A branch parte da `main` atualizada e tem **uma única mudança**.
- [ ] Compila sem avisos com `make CFLAGS="-O2 -Wall -Wextra -Werror"`.
- [ ] Testei rodando o app de verdade por alguns minutos.
- [ ] Testei a janela larga (duas colunas) e estreita (uma coluna).
- [ ] Se mexi no ciclo de atualização: incluí as medições de **CPU e RAM antes e depois**.
- [ ] Se mudei a interface: incluí **capturas de tela**.
- [ ] Não adicionei dependências novas (ou isso foi aprovado numa *issue*).
- [ ] Não incluí o executável nem arquivos gerados.
- [ ] Atualizei o README se a mudança afeta uso, instalação ou funcionalidades.
- [ ] As mensagens de commit seguem o padrão.

---

## Como relatar um bug

Abra uma *issue* usando o modelo **"Relatar bug"** e informe:

- **O que aconteceu** e **o que você esperava**.
- **Como reproduzir**, passo a passo.
- **Ambiente:**
  ```bash
  cat /etc/os-release | head -3          # distribuição
  uname -r                               # versão do kernel
  echo $XDG_SESSION_TYPE $XDG_CURRENT_DESKTOP   # Wayland/X11 e ambiente gráfico
  lspci -k | grep -A3 -Ei 'vga|3d|display'      # GPUs e drivers
  ```
- **Captura de tela**, se for algo visual.
- **Mensagens no terminal**, rodando o app com `./monitor-recursos`.

**Falhas de segurança** não devem ser relatadas em *issues* públicas. Use a aba *Security*
do repositório ("Report a vulnerability").

---

## Como sugerir uma funcionalidade

Abra uma *issue* usando o modelo **"Sugerir funcionalidade"** e descreva:

- **Qual problema** a funcionalidade resolve para o usuário.
- **Como você imagina** que ela apareça na tela (um rascunho ajuda muito).
- **De onde viriam os dados** (`/proc`, `/sys`…) e **com que frequência** precisariam ser lidos.
- **Impacto esperado no desempenho.**

---

## Revisão e aprovação

- Todo pull request passa pela **CI**, que compila com `-Werror`. Ela precisa estar verde.
- Pelo menos **uma revisão** de quem mantém o projeto é necessária para o merge.
- A revisão pode pedir ajustes. Responda nos comentários e envie novos commits na mesma branch.
- O merge é feito com **squash**, então o histórico da `main` fica com um commit por pull
  request.
- Pull requests sem atividade por 30 dias depois de um pedido de ajuste podem ser fechados.
  Eles podem ser reabertos a qualquer momento.

---

## Código de conduta

Este é um projeto aberto e acolhedor. Esperamos de todas as pessoas que participam:

- **Respeito.** Critique ideias e código, nunca pessoas.
- **Paciência com iniciantes.** Todo mundo começou de algum lugar, e explicar é parte do
  trabalho.
- **Linguagem inclusiva**, sem ofensas, assédio ou discriminação de qualquer tipo.
- **Boa-fé.** Presuma que a outra pessoa quer o melhor para o projeto.

Comportamentos inadequados podem levar à remoção de comentários, ao fechamento de *issues* e
pull requests ou ao bloqueio no repositório. Para relatar algum problema de conduta, entre em
contato com quem mantém o projeto pelo GitHub.
