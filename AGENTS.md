# Contrato de trabalho

Este documento vale para humanos e agentes que trabalham no StagEasy. O board do GitHub mostra o estado. Os labels são a fonte de verdade legível por automação.

## Fluxo

```text
Backlog -> Refining -> Todo -> Plan -> In Progress -> Ready -> QA -> Done
```

| Estado | Significado | Portão de saída |
|---|---|---|
| Backlog | Ideia registrada, sem análise | Orquestrador inicia o refinamento |
| Refining | Dúvidas, escopo e critérios em construção | Spec comentada e `aprovado/refinamento` |
| Todo | Refinamento aprovado, pronto para distribuir | Especialista atribuído |
| Plan | Especialista prepara o plano passo a passo | `aprovado/plano` |
| In Progress | Implementação autorizada | PR aberto com CI verde |
| Ready | PR pronto | Vera inicia o QA |
| QA | Validação independente | Veredito PASS com evidência |
| Done | Entrega aceita | DMG do commit final gerado |

Estados auxiliares: `estado/bloqueado`, `estado/aguardando-aprovacao`, `qa/reprovado`.

## Portões

1. Nada entra em `Todo` sem `aprovado/refinamento`.
2. Nada entra em `In Progress` sem `aprovado/plano`.
3. Nada entra em `Done` sem QA aprovado e `entrega/dmg-ok`.
4. Só o dono do projeto aplica `aprovado/*`. Agente nunca aprova o próprio trabalho.
5. Aprovação é explícita: comando `/aprovar refinamento` ou `/aprovar plano`, ou label aplicado pelo dono.

## Refinamento

A saída do refinamento é um comentário com:

- Objetivo em uma frase.
- Escopo e fora de escopo.
- Dúvidas levantadas e respostas.
- Critérios de aceite verificáveis.
- Área, riscos e agente sugerido.
- Impacto no DMG.

Especialistas podem ser chamados: Forge para viabilidade técnica, Proto para fluxo de UI, Vera para critérios testáveis.

## Plano

O plano vem antes do código e lista:

- Arquivos e módulos que mudam, em ordem.
- Contratos e dados afetados.
- Testes que provam cada critério.
- Riscos e plano de reversão.
- Se gera DMG novo.

## QA

Vera valida contra o pedido original, não contra o que o dev diz que fez. O veredito tem evidência: comandos, saída, artefato ou trecho de código.

Falhou: label `qa/reprovado`, comentário com o que falhou, card volta para `In Progress`.

## Regra do DMG

O produto final é um DMG. Portanto:

- PR pode gerar DMG de teste com a label `build/dmg`, sem publicar release.
- `main` sempre gera DMG em `.github/workflows/dmg.yml`.
- QA valida o artefato do mesmo commit do PR.
- Após o merge, o build de `main` precisa terminar com sucesso no commit do merge.
- `entrega/dmg-ok` só é aplicado por automação, com o link do DMG.
- Se o DMG de `main` falhar, a issue volta para `In Progress` e não fecha.

## Git

- `main` é protegida: só entra por PR com aprovação.
- Um PR por assunto, vinculado a uma issue (`Closes #123`).
- Commits em Conventional Commits.
- Nenhum segredo no repositório, em issue ou em comentário.

## Agentes

| Agente | Papel |
|---|---|
| Orquestrador | Ponto de entrada, refinamento, distribuição, revisão |
| Forge | Desenvolvimento fullstack e plano técnico |
| Proto | Protótipo de UI em React + Tailwind |
| Vera | QA de front, backend e empacotamento |
| Dr. Eggbot | Criação de novos agentes |
