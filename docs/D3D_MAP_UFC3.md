# UFC 3 — mapa da biblioteca D3D do XDK (para o TRUE NATIVE completo)

UFC 3 linka o XDK 2.0.20500 (cabeçalho do XEX: xam / xboxkrnl 2.0.20500.0). A biblioteca D3D fica em
~0x82367000–0x8238F000. O hook do wwe2k14-recomp (src/d3d_layer*.h, d3d_noring*.h, d3d_shader_bind.h, d3d_textures*)
foi feito para WWE 2K14, com a biblioteca em 0x82CA6BE0–0x82CCCF30.

## Confirmado (2026-12-07)

O **layout do device é o mesmo**:
- dirty masks u64 em +0/+8/+16/+24/+32 e pre-pass em +40
- VS floats em +1920 → reg 0x4000; PS floats em +6016 → reg 0x4400
- palavra HiZ em +10560; bloco 0x2200 em +10548
- byte +11068; fence em +11036; +13844

| Função | 2K14 | UFC 3 | Como foi achado |
|---|---|---|---|
| Present (chama VdSwap e VdGetSystemCommandBuffer) | ? | 0x8237BD60 | único chamador do import VdSwap (thunk 0x8324BEF4) |
| Init ring (chama VdInitializeRingBuffer) | ? | 0x823707E0 | único chamador do thunk 0x8324BE54 |
| HiZ / pre-pass (dev+40 & main, r5 = dev+10560) | 0x82CBD098 | 0x8237E230 | chamada no flush após `ld 40(dev)` |
| Banco de floats VS/PS (r5 0x4000/0x4400, r6 dev+1920/6016) | 0x82CBD7C0 | 0x8237E960 | idem |
| Shader bind (bits 17-20 da máscara principal) | 0x82CBE558 | 0x8237F788 | `rlwinm r11,r30,0,11,14` antes da chamada |
| Formador de runs (type-0) | 0x82CBD428 | 0x8237E5C8 | chamado com `rldicr r4,mask,...` |
| Cauda de constantes | 0x82CBD668 | 0x8237E808 | idem |

Escritores de draw com o flush **inline** (no 2K14 era uma função só, 0x82CB19E0). Todos leem as máscaras e chamam
os helpers acima:
- 0x823832E8 (303 instruções)
- 0x823837A8 (336)
- 0x82383CE8 (261)
- 0x82384100 (285)
- 0x82385E98 (493)
- 0x8238AFC0 (560)
- 0x8238C3A0 (1108)
- 0x8238E000 (416)

Variantes que recebem uma máscara externa em r4 (state block / replay): 0x82373540 e 0x82374010 (esta chama a
0x82373540 quando `(*r4 & 15) == 10`).

O delta 2K14 → UFC fica perto de 0x93EE60 nos helpers de flush e deriva nas outras regiões. Os palpites por delta
para ring / fence / clear / resolve / texturas **não** foram conferidos.

## Falta (o porte do hook)
1. Identificar qual escritor é DrawIndexedVertices (prim, start, count, com o IB do device) e achar a tabela de
   primitivas (no 2K14, `lis -32256` + 7032 = 0x82001B78). O offset do IB (2K14: dev+12812) não apareceu nesses
   escritores: conferir.
2. Ring: reserva (2K14 0x82CB70E0), troca de segmento (0x82CB6EA8), submit (0x82CB5EF0) e fence (0x82CB63D0).
3. Clear (0x82CB52B8), Resolve (0x82CAFB88 → núcleo 0x82CAEA30) e a GPR split (0x82CB0F58).
4. Portar d3d_layer.h (token 0x7C) para os escritores do UFC. Depois noring 1→3, textures e owned (a ordem do 2K14:
   d3d_owned.h).

Listagem PPC: script que extrai os comentários `// instr` de generated/default/ufc3_recomp.*.cpp (cada
`DEFINE_REX_FUNC` vira `sub_X:`).
