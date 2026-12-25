# Plaque support et boîtier rail DIN

La P4 et le shield EthTInfo s'enfichent sur une plaque à trous double face de 10 × 24 trous (30,2 × 70,2 × 1,6 mm,
trous métallisés obligatoires) : la P4 et les petits composants sur la face 1, le shield et le bornier du compteur d'eau sur la
face 2. Le tout tient dans un boîtier rail DIN de 3 modules, à imprimer.

| Fichier | Usage |
|---|---|
| `plaque_10x24_double_face.svg` | plan de soudure des deux faces |
| `gen_double_face.py` | source du plan : `python3 gen_double_face.py` le régénère et contrôle liaisons et isolations |
| `plaque_v2.svg` | **plan v2, plus simple à souder** (nouvelle plaque) ; voir plus bas |
| `plaque_v2_s3.svg` | la même plaque v2, avec les noms de broches de l’ESP32-S3-ETH |
| `gen_plaque_v2.py` | source des deux plans v2, avec les mêmes contrôles |
| `stl/boitier_lateral/` | les pièces à imprimer, communes aux deux cartes |
| `boitier_lateral.scad` | source du boîtier (OpenSCAD), cotes réglables en tête de fichier |
| `vue_3d_*.png` | vues 3D du boîtier et des cartes dedans |

## Composants

| Repère | Composant | Qté |
|---|---|---|
| J1, J2 | barrette femelle 1×20, pas 2,54, hauteur 8,5 mm (P4) ; 17 points suffisent, depuis la rangée A | 2 |
| J3 | barrette mâle 2×5, pas 2,54 (shield) | 1 |
| J4 | bornier à vis 2 pôles, 11 mm de haut au plus, entrée des fils vers le bas (compteur d'eau) | 1 |
| R1 | 2,2 kΩ 1/4 W (tirage) | 1 |
| R2 | 1 kΩ 1/4 W | 1 |
| C1 | céramique 100 nF | 1 |
| D1, D2 | 1N4148 | 2 |
| J5 | sonde de gel, facultatif : bornier à vis 2 pôles identique à J4 | 1 |
| R3 | sonde de gel : 2,2 kΩ 1/4 W (tirage) | 1 |
| R4 | sonde de gel : 100 Ω 1/4 W | 1 |
| | sonde de gel : DS18B20 étanche, 3 fils | 1 |
| | colliers de câble de 3,5 mm de large au plus (boîtier) | 2 |

Serrez les fils du compteur d'eau carte sortie du boîtier : ses vis ne sont plus accessibles ensuite.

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
5. Enfichez la carte, le PoE et le shield sur la plaque.
6. Enfilez un collier dans le tunnel en haut du bac et passez le câble du haut par son trou. Vissez les deux câbles sur
   leurs borniers, carte sortie du boîtier :

   | | ESP32-P4-ETH | ESP32-S3-ETH |
   |---|---|---|
   | sens | USB-C en haut | **tête en bas** : Ethernet et USB-C en bas |
   | en haut | câble Linky | câble du compteur d'eau |
   | en bas | RJ45, câble du compteur d'eau | RJ45, câble Linky |

7. Entrez la carte par le côté ouvert, jusqu'à ce que les crochets la retiennent, puis serrez le collier du haut.
8. Attachez le câble du bas à l'ancre avec l'autre collier, puis glissez l'ancre par le côté dans son encoche.
9. Posez le couvercle par le côté, décalé de 10 mm vers la façade, et poussez-le vers le rail jusqu'au clic. Pour
   l'ouvrir, soulevez la languette du nez à l'ongle et faites-le coulisser dans l'autre sens.

**L'USB-C n'est plus accessible une fois le boîtier fermé** : installez le firmware avant, les mises à jour suivantes se font
par la page web.

Le Linky (I1, I2, sans polarité) se raccorde au bornier vert du shield. Reliez le blindage du câble du compteur d'eau au GND, de ce côté seulement. Laissez celui du câble
Linky non raccordé et isolé aux deux bouts ; en cas de parasites, reliez-le au GND du bornier du compteur d'eau, jamais à I1, I2 ou A.
Les passages sont prévus pour une gaine de 6,1 mm (`d_cable`).

## Sonde de gel (facultatif)

Une sonde DS18B20 posée sur le tuyau, à côté du compteur d'eau, surveille le gel. Elle partage le câble du compteur.
L'ajout est surligné en jaune sur le plan et se fait sur une plaque déjà montée, P4 et shield retirés.
Tous les trous sont donnés avec les lettres de la face 2.

| Élément | Trous |
|---|---|
| J5, même orientation que J4 | A3 (DATA), A1 (3V3 sonde) |
| R3 2,2 kΩ | M1 – I1 |
| R4 100 Ω | G1 – C1 |
| ponts nus, face 2 | O1 – N1 – M1, puis I1 – H1 – G1 |
| ponts nus, face 1 | C3 – A3, puis C1 – A1 |
| fils isolés, face 2 | O9 – O1 (DATA), N1 – C3 (DATA), M4 – H1 (3V3) |

Attention : D3, juste au-dessus de C3, est au GND. Avant de remettre la P4, vérifiez au multimètre l'absence de
court-circuit entre A3, A1, le GND et le 3V3. Entre A1 et le 3V3 on doit lire 100 Ω, entre A3 et le 3V3 2,2 kΩ.

| Fil du câble | Côté plaque | Côté compteur |
|---|---|---|
| 1 | J4 IMP | compteur, impulsion |
| 2 | J4 GND | compteur, commun, et GND de la sonde |
| 3 | J5 DATA | sonde, DATA |
| 4 | J5 3VS | sonde, VDD |
| blindage | J4 GND | coupé et isolé |

Avec un câble à paires torsadées, mettez IMP et GND dans la même paire. Un condensateur de 100 nF entre VDD et GND,
au ras de la sonde, est conseillé. Les couleurs des sondes varient : vérifiez la fiche. Serrez les 4 fils et le
blindage carte sortie du boîtier.
Activez ensuite la sonde dans Réglages › Eau › Surveillance du gel.

## Plan v2 : soudure simplifiée

`plaque_v2.svg` est un tracé refait de zéro, pour une nouvelle plaque. Mêmes composants. Le shield ne bouge pas, les
deux borniers forment un seul bloc de 5 plots. Le boîtier est le même. Tous les composants sont sur la face 1, sous la P4 sauf C1, et
il n'y a aucun fil isolé.

Le tracé est prévu pour utiliser les pattes des composants comme fils : pliez-les sur la face 2 en suivant les trous
indiqués, puis soudez. Il reste 5 petits fils nus (6 avec la sonde de gel), que des chutes de pattes peuvent remplacer s'ils
sont assez longs. « puis » : la patte ou le fil traverse la plaque et continue sur l'autre face.

- Trous nommés comme sur les plaques marquées A à J (colonnes) et 1 à 24 (lignes), A1 en haut à gauche de la face 1. Un trou
  garde le même nom sur les deux faces : sur la face 2, la colonne A est donc à droite. (Le plan v1 garde l'ancien repérage.)
- Gardez les pattes entières jusqu'au pliage : la plus longue liaison en demande 24 mm (D2).
- Si les pattes de C1 sont trop courtes, terminez sa liaison GND avec un fil.
- Étamez les trous sous les pattes, **sauf F12, F13, G13, F14 et F15 (face 2)**, marqués d'une croix : ils sont derrière R3, D3, D4 et R4,
  et l'étain qui traverse pourrait toucher leurs pattes.
- Laissez vides les trous des connecteurs (J1 à J5) jusqu'à leur pose : arrêtez la patte au bord du trou.

Différences avec la v1, à ne pas mélanger :

| | v1 | v2 |
|---|---|---|
| P4 : TIC / LED / impulsion / sonde | GPIO 21 / 20 / 22 / 23 | GPIO 18 / 17 / 33 / 6 |
| S3 : TIC / LED / impulsion / sonde | GPIO 17 / 21 / 16 / 18 | GPIO 48 / 47 / 1 / 41 |
| J4 (face 2) | A7 IMP, A5 GND | **3 plots : J24 GND, H24 blindage, F24 IMP** |
| J5 (face 2) | A3 DATA, A1 3V3 sonde | **D24 3V3 sonde, B24 DATA** |
| firmware | `tools/build.sh p4-v1` ou `s3-v1` | `tools/build.sh p4-v2` ou `s3-v2` |

La v2 demande donc son propre firmware. GPIO23 (P4) ou GPIO18 (S3) reste libre
pour la sortie alarme du compteur d'eau, utilisable en même temps que la sonde.

J4 (3 plots) et J5 (2 plots) sont des borniers à vis au pas de **5,08 mm** (5,0 mm convient), clipsés ensemble avant la soudure :
un trou sur deux, de J24 à B24. Le boîtier prévoit 10 mm de haut, 26 mm de large et 5 mm au plus de part et d'autre des
pattes.

Protection de la sonde, au choix, chaque élément étant indépendant :

| Repère | Rôle | Si vous ne le montez pas |
|---|---|---|
| R5, 100 Ω | limite le courant des parasites vers l’entrée de la sonde | **un fil sur le même chemin** |
| D3, D4, 1N4148 | bloquent les tensions sous 0 V et au-dessus de 3,3 V | rien |
| R4, 100 Ω | protège le 3V3 d'un court-circuit dans le câble | **un fil sur le même chemin** |

Contrôles au multimètre avant d'enficher la P4 et le shield : pas de court-circuit entre 3V3 et GND, ni entre broches
voisines des barrettes ; 2,2 kΩ entre 3V3 et IMP, 1 kΩ entre IMP et I16 (GPIO33 sur la P4, GPIO1 sur la S3).

## Avec une ESP32-S3-ETH

Son connecteur a la même disposition que celui de la P4 (mêmes broches d'alimentation et de masse, autres GPIO) : les
plaques v1 et v2 conviennent toutes les deux, sans modification. Seul le firmware change.

- Enfichez-la **prise Ethernet vers l'extérieur et en haut**, VBUS en A9 : soudez donc ses barrettes du côté opposé à la
  prise Ethernet. L'USB-C et la carte microSD se retrouvent côté plaque.
- La prise Ethernet et l'USB-C sortent **en haut**, à côté du câble Linky, et dépassent la plaque d'environ 14 mm.
- **Dans le boîtier, elle se monte tête en bas** : prise Ethernet et USB-C en bas, compteur d'eau en haut (voir « Montage »).

## Impression

Imprimé et essayé en **ABS** ; l'ASA ou le PETG devraient convenir aussi (chaleur du tableau). Couche 0,2 mm, 3 périmètres. Les STL sont déjà orientés et **aucune pièce ne demande de
support**. Boîtier au format disjoncteur : 54 mm (3 modules) × 93,7 mm, 37,5 mm du rail à l'épaulement, nez de 54 × 44,6 mm qui
traverse le plastron. Ni vis ni colle.

| Pièce | Rôle |
|---|---|
| `bac.stl` | boîtier, crochet de rail et verrou à ressort d'un seul bloc, imprimé couché sur le flanc |
| `couvercle.stl` | flanc gauche, coulisse dans une rainure et se verrouille au nez |
| `ancre.stl` | ferme le bas et retient le câble |
| `essai_rail.stl` | facultatif : la tranche basse du bac, pour essayer le verrou sur le rail avant la grande pièce |

- Le verrou est imprimé en place : décollez-le doucement avec un tournevis dans sa fente. S'il reste soudé, augmentez `jeu_v`.
- Mesurez un disjoncteur en place, disjoncteur général coupé : du rail à sa façade, sans la manette. Le nez est fait
  pour 65 mm ; sinon, changez `prof` et exportez à nouveau le bac et le couvercle.
- L'arrière du plastron doit être à plus de 38 mm du rail et sa découpe faire au moins 45 mm de haut.
- **Avant d'imprimer**, tout enfiché, mesurez depuis la plaque : 31 mm au plus jusqu'au point le plus haut du PoE (face 1),
  17,4 mm au plus jusqu'à celui du shield (face 2).
- La prise Ethernet de la P4 est environ 7 mm en retrait : vérifiez que vous pouvez atteindre le clip de votre fiche.

## Sécurité

Le boîtier ne contient que de la très basse tension. Dans le tableau, gardez les câbles Linky, eau et Ethernet
séparés du 230 V, et coupez le disjoncteur général avant d'y intervenir.
