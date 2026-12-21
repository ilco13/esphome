# Plaque support et boîtier rail DIN

La P4 et le shield EthTInfo s'enfichent sur une plaque à trous double face de 10 × 24 trous (30,2 × 70,2 × 1,6 mm,
trous métallisés obligatoires) : la P4 et les petits composants sur la face 1, le shield et le bornier IZAR sur la
face 2. Le tout tient dans un boîtier rail DIN de 3 modules, à imprimer.

| Fichier | Usage |
|---|---|
| `plaque_10x24_double_face.svg` | plan de soudure des deux faces |
| `gen_double_face.py` | source du plan : `python3 gen_double_face.py` le régénère et contrôle liaisons et isolations |
| `stl/double_face/` | les 4 pièces à imprimer |
| `boitier_double_face.scad` | source du boîtier (OpenSCAD), cotes réglables en tête de fichier ; `piece = "vue"` montre la carte dans le boîtier |
| `vue_3d_*.png` | vues 3D de la carte dans le boîtier |

## Composants

| Repère | Composant | Qté |
|---|---|---|
| J1, J2 | barrette femelle 1×20, pas 2,54, hauteur 8,5 mm (P4) ; 17 points suffisent, depuis la rangée A | 2 |
| J3 | barrette mâle 2×5, pas 2,54 (shield) | 1 |
| J4 | bornier à vis 2 pôles, 11 mm de haut au plus, entrée des fils vers le bas (IZAR) | 1 |
| R1 | 2,2 kΩ 1/4 W (tirage) | 1 |
| R2 | 1 kΩ 1/4 W | 1 |
| C1 | céramique 100 nF | 1 |
| D1, D2 | 1N4148 | 2 |
| | vis M3×6 fraisées (platine) | 4 |

Les vis de J4 sont accessibles par la fenêtre du flanc gauche, boîtier sorti du rail : serrez l'IZAR avant de clipser.

### Valeurs acceptées

| Repère | Accepté |
|---|---|
| R1 | 1 à 4,7 kΩ |
| R2 | 470 Ω à 4,7 kΩ |
| C1 | 100 nF à 1 µF, 10 V ou plus, avec (R1 + R2) × C1 ≤ 5 ms (en kΩ et µF) |

Tolérance de 5, 10 ou 20 % indifférente. Puissance : 1/8 W suffit.

### Sens des diodes (trous de la face 1, A en haut)

| Diode | Anneau | Autre patte | Rôle |
|---|---|---|---|
| D1 | S8 (IMP) | S3 (GND) | bloque les tensions négatives |
| D2 | L5 (3V3) | P5 (IMP) | bloque les tensions au-dessus de 3,3 V |

## Montage

1. Les lettres imprimées diffèrent selon la face : A est en haut (côté USB-C) sur la face 1, X sur la face 2.
2. Soudez J3 et J4, puis les composants et fils de la face 1, puis les fils de la face 2, et **J1 et J2 en dernier**.
   Enfichez la P4 dans ses barrettes pendant la soudure pour qu'elles restent alignées.
3. Sans la P4 ni le shield, vérifiez au multimètre qu'il n'y a pas de court-circuit entre 3V3 et GND.
4. **Le shield n'a pas de détrompeur.** Son bornier vert est dirigé vers le haut (côté USB-C). Un shield décalé ou
   retourné peut être détruit : suivez le repère de la broche 1 sur le plan.
5. Glissez le loquet dans la platine par l'arrière, le trou du ressort sur le pion. Vissez la platine au dos du corps,
   depuis l'intérieur, avec les 4 vis fraisées.
6. Enfichez P4, PoE et shield sur la plaque, glissez l'ensemble dans les rainures depuis la façade et clipsez le
   couvercle, qui bloque la plaque. Les trous M3 de la plaque ne servent pas.

Le Linky (I1, I2, sans polarité) se raccorde au bornier vert du shield, en haut du boîtier. Si sa fiche se
retire, câblez-la dehors puis enfoncez-la par l'ouverture du haut. Sinon, passez d'abord le câble par cette ouverture,
vissez-le sur le shield déposé, puis enfichez le shield et glissez la plaque. L'IZAR et le RJ45 sont en
bas. Reliez le blindage du câble IZAR au GND, de ce côté seulement.

## Impression

PETG ou ASA conseillé (chaleur du tableau), couche 0,2 mm, 3 périmètres, sans supports. Les STL sont déjà orientés.
Boîtier de 54 × 85,6 mm, 41 mm depuis le rail.

- Imprimez d'abord la platine et le loquet et essayez-les sur votre rail.
- **Avant d'imprimer le corps**, tout enfiché, mesurez depuis la plaque : 30,4 mm au plus jusqu'au point le plus haut du
  PoE (face 1), 16,9 mm au plus jusqu'à celui du shield (face 2). Sinon, ajustez `poe_h` et `shield_h`.

## Sécurité

Le boîtier ne contient que de la très basse tension. Dans le tableau, gardez les câbles Linky, IZAR et Ethernet
séparés du 230 V, et coupez le disjoncteur général avant d'y intervenir.
