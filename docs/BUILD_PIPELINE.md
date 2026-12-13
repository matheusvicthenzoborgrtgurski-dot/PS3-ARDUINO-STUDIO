# Build pipeline — decisão técnica

## Decisão

O PS3 Arduino Studio terá um pipeline próprio no GitHub Actions, usando C + PSL1GHT para gerar um homebrew nativo e, quando a estrutura estiver pronta, um PKG instalável.

Vamos reaproveitar o método de trabalho já conhecido (compilação automatizada no GitHub Actions e SDK PSL1GHT), mas não copiar arquivos de build de outro projeto às cegas. O pipeline será independente para evitar dependências, nomes de arquivos, IDs ou configurações específicas de outro aplicativo.

## Por que essa é a melhor opção

- Mantém o Arduino Studio independente dos outros projetos.
- Permite compilar na nuvem pelo celular, sem exigir um ambiente Linux local.
- Mantém o alvo nativo do PS3; não transforma o aplicativo em página web ou app Android.
- Facilita validar cada etapa com um artefato instalável no console.

## Ordem de implementação

1. Confirmar a versão/distribuição do PSL1GHT e as ferramentas disponíveis no ambiente de build.
2. Criar um esqueleto mínimo em C que inicialize e encerre corretamente no PS3.
3. Adicionar um workflow do GitHub Actions que compile esse esqueleto e publique os artefatos de diagnóstico.
4. Validar o ELF no console; só então acrescentar empacotamento PKG e testar a instalação.
5. Construir a Interface 1.0 sobre essa base validada.

## Regras de segurança técnica

- Não inventar APIs do PSL1GHT: conferir headers, exemplos e assinaturas da versão usada.
- Fixar versões das ferramentas para que builds sejam reproduzíveis.
- Falhar explicitamente quando uma dependência estiver ausente; não mascarar erros.
- Não incluir compilador AVR, upload USB ou monitor serial na Interface 1.0.
- Não incluir chaves, tokens ou credenciais nos fontes, artefatos ou PKG.

## Limite atual

O repositório PS3 Arduino Studio ainda contém apenas a documentação inicial; não há código-fonte nem workflow de compilação para adaptar. O repositório antigo do PS3 TYPING MASTER não apareceu entre os repositórios acessíveis nesta conexão do GitHub. Portanto, esta decisão reaproveita a estratégia geral, mas não afirma que o YAML, Makefile ou as versões do SDK foram copiados ou validados.

A próxima implementação deve começar pela identificação verificável do toolchain PSL1GHT e pela criação do esqueleto mínimo, antes da interface completa.


## Verificação do SDK (13/12/2026)

A documentação atual do projeto oficial `ps3dev/PSL1GHT` esclarece que PSL1GHT é o SDK, mas o ambiente completo recomendado é o repositório mestre `ps3dev/ps3dev`, que reúne toolchain, bibliotecas e PSL1GHT. O toolchain é fornecido pelo projeto `ps3toolchain`.

Referências oficiais consultadas:
- https://github.com/ps3dev/ps3dev
- https://github.com/ps3dev/PSL1GHT
- https://github.com/ps3dev/ps3toolchain

O ambiente documentado usa as variáveis:
```sh
PS3DEV=/usr/local/ps3dev
PSL1GHT=$PS3DEV
PATH=$PATH:$PS3DEV/bin:$PS3DEV/ppu/bin:$PS3DEV/spu/bin
```

O README do PSL1GHT confirma que aplicações são compiladas pelo `Makefile` de cada exemplo; exemplos podem produzir `.elf` e `.self`, e o alvo `make pkg` existe nos exemplos que fornecem empacotamento. Portanto, não vamos presumir que todo projeto tenha esse alvo nem copiar um Makefile sem conferir.

Para a primeira tela 2D, não vamos adicionar dependências opcionais de shaders/Cg ou bibliotecas gráficas extras sem necessidade. Primeiro será escolhido e validado um exemplo oficial de inicialização/gráficos que compile com o ambiente fixado.

## Próximo passo verificável

Antes de escrever o workflow, obteremos um exemplo mínimo oficial compatível com o toolchain escolhido e registraremos:
- versão/revisão do ambiente;
- comandos reais de compilação;
- nomes e caminhos reais dos artefatos;
- dependências necessárias para o exemplo escolhido.

Somente depois disso o workflow do Arduino Studio será criado. Isso evita gerar um PKG que compila parcialmente ou abre com tela preta.


## Bootstrap inicial (13/12/2026)

Foi adicionado um primeiro esqueleto nativo:
- `Makefile` baseado na estrutura do exemplo oficial PSL1GHT `samples/graphics/blitting`;
- inicialização RSX baseada no `rsxutil.cpp` do mesmo exemplo;
- loop principal com callback de saída do sistema e leitura básica do controle;
- tela de teste em cor escura, sem assets nem dependências gráficas opcionais;
- metadados iniciais do pacote: título `PS3 Arduino Studio`, APPID `ARDUINO1`.

Esta etapa é somente um teste de inicialização e apresentação de quadro. Ainda não contém a interface IDE, editor, teclado USB, mouse, compilador Arduino ou upload de placas.

**Estado de validação:** arquivos adicionados ao repositório, mas ainda não compilados em um ambiente PS3DEV e não testados no console. Não considerar o PKG disponível até que o workflow compile e o teste físico confirme abertura/saída corretas.

A origem técnica do esqueleto está no exemplo público oficial:
https://github.com/ps3dev/PSL1GHT/tree/master/samples/graphics/blitting
