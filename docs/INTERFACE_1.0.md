# Interface 1.0 — especificação

## Referência visual
A imagem de referência fornecida pelo usuário é o Arduino IDE 2.0: janela escura, barra de ações no topo, seletor de placa, navegação vertical à esquerda, editor amplo e console inferior.

## Layout
1. **Barra superior** — Verificar, Upload, Depuração (futura), seletor de placa e monitor serial (futuro).
2. **Barra lateral** — Explorador de arquivos, placas, bibliotecas, depuração e pesquisa.
3. **Editor** — Aba do arquivo ativo, numeração de linhas, fonte monoespaçada nítida, cores de sintaxe e rolagem vertical/horizontal.
4. **Console inferior** — Painel expansível/recolhível; mensagens de compilação, erros e avisos serão integrados futuramente.
5. **Barra de status** — Linha/coluna, UTF-8 e estado da placa.

## Direção visual
- Tema escuro grafite.
- Verde-água para ações primárias e seleção.
- Roxo como cor secundária discreta.
- Texto nítido; evitar bitmaps ampliados e elementos pixelados.
- Layout para 720p e 1080p.

## Interação
- Controle: navegação por foco e confirmação/voltar.
- Teclado USB: edição e atalhos.
- Mouse USB: seleção e interação com painéis.
- O cursor do mouse deve manter estado entre quadros; não recriar sua posição a cada frame.

## Fora do escopo desta etapa
- Compilador AVR-GCC.
- Arduino CLI.
- Gravação de firmware pela USB.
- Monitor serial funcional.
- Gerenciador/instalador de bibliotecas.