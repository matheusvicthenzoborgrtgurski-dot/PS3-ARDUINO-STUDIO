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
