// Boîtier rail DIN 3 modules au format disjoncteur, plaque 10x24 double face montée SUR LA TRANCHE
// Mêmes pièces pour les deux cartes : la coque (avec le nez qui traverse le plastron), le dos (attache de rail et verrou
// d'un seul bloc) et une cale. La S3 se monte tête en bas : son Ethernet sort en bas, comme celui de la P4 ; la cale va
// au-dessus de la plaque avec la P4, au-dessous avec la S3.
// x : largeur, y : bas -> haut du tableau, z : rail -> façade (z = 0 : jonction dos / coque, z = -6 : face du rail)
// Repère de la plaque : bx = 0 .. 30,2 (vue face 1), by = 0 (haut) .. 70,2 ; voir gen_plaque_v2.py et gen_double_face.py

piece = "vue";          // coque | dos | cale | vue ; `carte` et `plaque` ne changent que la vue et les contrôles
carte  = "p4";          // p4 : ESP32-P4-ETH, USB-C en haut ; s3 : ESP32-S3-ETH, tête en bas
plaque = 2;             // 2 : plaque_v2.svg ; 1 : plaque_10x24_double_face.svg
s3 = carte == "s3";
bloc5 = plaque == 2;    // un seul bornier de 5 plots au pas de 5,08 (3 IZAR + 2 sonde), colonnes 2 à 10

/* ---- mesures ---- */
prof  = 65;             // du rail à la façade du nez ; à régler sur celle des disjoncteurs voisins
nez_h = 44.6;           // hauteur du nez (découpe du plastron : 45 mm au moins)
pcb   = [30.2, 70.2, 1.6];
poe_h = 17.8;           // point le plus haut du module PoE au-dessus de la carte (estimé sur photo : 17,6)
shield_h = 4.3;         // point le plus haut du shield, à partir de 12,6 mm de la plaque (estimé sur photo : 4,1)
d_cable = 7;            // passages des câbles Linky et IZAR
jeu_v = .5;             // jeu autour du verrou imprimé en place ; 0,6 s'il reste collé
/* ----------------- */

L = 54; nez_l = L; e = 1.8; ep = 2; P = 6;              // P : épaisseur du dos
s3_h = 14.5;                                 // S3 : la prise Ethernet dépasse la plaque (plan Waveshare)
Hb = 90;                                     // hauteur extérieure
y_bas = 11.9; cale_h = 4.7; y_haut = y_bas + pcb[1] + cale_h + .2;    // butées de l'ensemble plaque + cale
fond = -1;                                   // bord arrière de la plaque, dans la rainure du dos
xb = e + 11 + 1.6 + shield_h + .7 + pcb[2];  // plan de la face 1 ; la face 2 est en xb - 1,6
x2 = xb - pcb[2];
xp = xb + 11 + 1.6;                          // dessus de la carte
zs = fond + pcb[0] + .3;                     // intérieur de l'épaulement : il bloque l'avant de la plaque
corps_z = zs + ep;                           // 31,5 ; + dos 6 = 37,5 mm du rail à l'épaulement
yh = y_bas + pcb[1];                         // bord haut de la plaque (P4)
yc = 42.8;                                   // axe du rail et du nez
function Yb(y) = yh - y;                     // y de la plaque -> y du boîtier
function Zb(d) = fond + d;                   // distance au bord arrière de la plaque -> z du boîtier
function Zc(x) = fond + pcb[0] - x;          // x de la plaque (vue face 1) -> z : la colonne 1 est côté façade
zp4 = Zb(15.1); zcab = Zc(13.83);            // milieu des prises ; passage de câble le plus en avant
// place ce qui est dessiné pour la P4 : la S3 est tournée d'un demi-tour autour de x
module pose() if (s3) translate([0, y_bas + cale_h + .1 + yh, 2*fond + pcb[0]]) rotate([180, 0, 0]) children(); else children();
vis = [for (x = [5, L - 4], y = [5, Hb - 5]) [x, y]];   // M3x6 fraisées, par l'arrière
$fn = 40;
echo(jeu_poe = L - e - (xp + poe_h));

module rbox(d, r = 1.5) linear_extrude(d[2]) offset(r) offset(-r) square([d[0], d[1]]);

// trou oblong : c = centre, d = diamètre, a = longueur en plus selon z ; axe y ou x
module trou_y(c, d, a = 0, h = e + 2) hull() for (k = [-a/2, a/2]) translate([c[0], c[1], c[2] + k]) rotate([-90, 0, 0]) cylinder(d = d, h = h);
module trou_x(c, d, a = 0, h = e + 2) hull() for (k = [-a/2, a/2]) translate([c[0], c[1], c[2] + k]) rotate([0, 90, 0]) cylinder(d = d, h = h);
module txt(t, h) linear_extrude(1) text(t, h, halign = "center");

/* ---- coque et nez ---- imprimés façade contre le plateau, supports sous les deux épaulements */
module coque() {
  x0 = (L - nez_l) / 2; y0 = yc - nez_h / 2; zf = prof - P; en = 1.8;
  difference() {
    union() {
      difference() {
        union() {
          rbox([L, Hb, corps_z]);
          translate([x0, y0, corps_z - 1]) rbox([nez_l, nez_h, zf - corps_z + 1 - .8]);
          hull() {
            translate([x0, y0, zf - .81]) rbox([nez_l, nez_h, .01]);
            translate([x0 + .8, y0 + .8, zf - .01]) rbox([nez_l - 1.6, nez_h - 1.6, .01], .8);
          }
        }
        translate([e, e, -1]) rbox([L - 2*e, Hb - 2*e, zs + 1], .6);
        translate([x0 + en, y0 + en, zs - 1]) rbox([nez_l - 2*en, nez_h - 2*en, zf - ep - zs + 1], .6);
      }
      // la plaque : pincée à l'avant entre des nervures, appuyée sur toute sa profondeur côté face 1 ;
      // côté face 2 rien ne gêne les borniers, l'arrière est tenu par la rainure du dos
      for (y = [[y_bas, y0], [y0 + nez_h, y_haut]], x = [x2 - 1.55, xb + .15]) translate([x, y[0], zs - 1]) cube([1.4, y[1] - y[0], 1.5]);
      for (y = [[y_bas - 1, y_bas + cale_h + 2], [yh - 1.5, y_haut + .5]]) translate([xb + .15, y[0], 0]) cube([1.6, y[1] - y[0], zs + .5]);
      for (y = [[e - .5, y_bas - .1], [y_haut, Hb - e + .5]]) translate([x2 + .3, y[0], 0]) cube([xb - x2 + 1.45, y[1] - y[0], zs + .5]);
      // plots des vis, amincis vers le coin : pas de support
      for (p = vis) hull() {
        translate([p[0], p[1], 0]) cylinder(d = p[0] < L/2 ? 7 : 5.6, h = 5);        // à droite, la prise Ethernet passe à côté
        translate([p[0] < L/2 ? e : L - e, p[1] < Hb/2 ? e : Hb - e, 12]) cylinder(d = .6, h = .1);
      }
    }
    for (p = vis) translate([p[0], p[1], -1]) cylinder(d = 2.6, h = 6.5);
    // bas : RJ45 et USB-C de la S3 ; haut : USB-C de la P4 (surmoulage de fiche : 12,35 x 6,5 mm au plus)
    translate([xp - 1, -1, zp4 - 8.5]) cube([15.2, e + 2, 17]);
    for (u = [[xp - 3.2, -1], [xp + 1.6, Hb - e - 1]])
      hull() for (i = [-1, 1], k = [-1, 1]) translate([u[0] + i * 2.1, u[1], zp4 + k * 4.9]) rotate([-90, 0, 0]) cylinder(r = 1.5, h = e + 2);
    // câbles IZAR et Linky : encoches ouvertes vers l'arrière, les câbles se posent avec la plaque
    for (y = [-1, Hb - e - 1]) hull() for (z = [-9, zcab]) translate([x2 - 5.5, y, z]) rotate([-90, 0, 0]) cylinder(d = d_cable, h = e + 2);
    // aération : flancs, et base du nez en haut et en bas, derrière le plastron
    for (x = [-1, L - 3], i = [x < 0 ? 1 : 0 : 7]) translate([x, 18 + i * 6.5, 6]) cube([4, 2.2, 16]);
    for (y = [y0 - 1, y0 + nez_h - en - 1], i = [0 : 9]) translate([L/2 - 19 + i * 4 , y, corps_z]) cube([2, en + 2, 4]);
    translate([L/2, yc + 3, zf - .5]) txt("ESPhome", 6.5);
    translate([L/2, yc - 8, zf - .5]) txt("LINKY  -  EAU", 3.8);
  }
}

/* ---- dos : fond, crochet de rail DIN 35 mm et verrou à ressort, imprimés d'un bloc ----
   z = 0 : contre la coque et contre le plateau, z = 6 : face du rail */
cx = 34.5; lx = 16; tv = 3;                  // verrou : axe (à côté de la plaque), largeur, épaisseur
lame = 1.6; res_h = 5;                       // ressort : épaisseur et hauteur des lames ; plus épais = plus dur, mais plus cassant
res_x = [cx - lx/2, L - 3.8];                // lames plus longues que le verrou n'est large : elles plient moins
pre = 1.2;                                   // le crochet est imprimé 1,2 mm trop haut : le ressort serre le rail (0,9 mm)
// profil en queue d'aronde : le verrou ne peut pas sortir vers l'intérieur ; m = marge de chaque côté
module queue(y0, y1, m, h, b = 0) translate([cx, y1, 0]) rotate([90, 0, 0]) linear_extrude(y1 - y0)
  polygon([[-lx/2 - m, -b], [lx/2 + m, -b], [lx/2 + m, 0], [lx/2 + m + 1, 1], [lx/2 + m + 1, h], [-lx/2 - m - 1, h], [-lx/2 - m - 1, 1], [-lx/2 - m, 0]]);
module verrou() {
  translate([0, yc + pre, 0]) {
  difference() {
    queue(-47.8, -11, 0, tv);                // dépasse de 4 mm sous le boîtier
    translate([cx - 3.5, -46.3, -1]) cube([7, 1.6, 9]);      // prise du tournevis
  }
  // crochet mobile : lèvre de 2,2 mm, rampe d'encliquetage
  translate([cx - lx/2, -17.7, tv - .01]) rotate([90, 0, 90]) linear_extrude(lx)
    polygon([[0, 0], [-6, 0], [-6, P - tv + 1.6], [0, P - tv + 5.4], [2.2, P - tv + 3.6], [0, P - tv + 1.4]]);
  }
  // ressort, soudé au dos en haut ; angles rentrants arrondis, c'est là qu'il casserait
  translate([0, yc, 0]) linear_extrude(res_h) offset(r = -1) offset(r = 1) {
    for (i = [0 : 3]) translate([res_x[0], -6.5 + i * 4.8]) square([res_x[1] - res_x[0], lame]);
    for (i = [0 : 4]) translate([i % 2 ? res_x[1] - 3 : res_x[0], i ? -11.3 + i * 4.8 : -12]) square([3, i == 4 ? 5.2 : i ? 4.8 + lame : 5.5 + lame]);
  }
}
module dos_fixe() {
  difference() {
    union() {
      rbox([L, Hb, P]);
      // crochet fixe haut : le rail (1 mm) passe dessous, lèvre à 45°
      translate([6, yc + 17.7, P - .01]) rotate([90, 0, 90]) linear_extrude(L - 12)
        polygon([[0, 0], [6, 0], [6, 4.8], [-2.2, 4.8], [-2.2, 3.6], [0, 1.4]]);
    }
    translate([x2 - .15, y_bas - .2, -1]) cube([pcb[2] + .3, y_haut - y_bas + .4, 1 - fond + .2]);   // rainure : plaque et cale
    for (y = [y_bas, y_haut - 11]) translate([x2 - 10.5, y, -1]) cube([10.6, 11, 1.6]);        // place du bloc de 5 plots
    queue(-1, yc - 9, jeu_v, P + 1, 1);
    translate([res_x[0] - jeu_v, yc - 10, -1]) cube([res_x[1] - res_x[0] + 2*jeu_v, 21.5, P + 2]);
    for (p = vis) translate([p[0], p[1], 0]) {
      translate([0, 0, -1]) cylinder(d = 3.4, h = P);
      translate([0, 0, .4]) cylinder(d1 = 3.4, d2 = 6.6, h = 1.6);
      translate([0, 0, 1.99]) cylinder(d = 6.6, h = P);
    }
  }
  // pontet qui retient le verrou côté rail
  translate([cx - lx/2 - 2.5, yc - 40, tv + .6]) cube([lx + 5, 8, P - tv - .6]);
}
module dos() { dos_fixe(); verrou(); }

module maquette() {
  // b(...) : boîte donnée en cotes plaque, de a à z selon x du boîtier
  module b(x0, x1, y0, y1, a, z) translate([a, Yb(y1), Zc(x1)]) cube([z - a, y1 - y0, x1 - x0]);
  color("#c9a86a") b(0, pcb[0], 0, pcb[1], x2, xb);
  color("#333") for (x = [6.21, 23.99]) b(x - 1.25, x + 1.25, 4.6, 55.5, xb, xb + 11);
  if (s3) {                                                            // cotes du plan Waveshare
    color("#246") b(4.6, 25.6, -13.98, 58.82, xb + 11, xp);
    color("silver") b(6.6, 23.6, -s3_h, 1, xp, xp + 13.3);
    color("silver") b(10.6, 19.6, -s3_h, -6.3, xp - 4.8, xp - 1.6);
    color("orange", .5) b(4.6, 25.6, 1.2, 41, xp, xp + poe_h);
  } else {
    color("#246") b(4.6, 25.6, 1.13, 79.13, xb + 11, xp);
    color("silver") b(7.1, 23.1, 58.9, 79.93, xp, xp + 13.3);
    color("silver") b(10.6, 19.6, -.27, 7, xp, xp + 3.2);
    color("orange", .5) b(4.6, 25.6, 18, 56, xp, xp + poe_h);
  }
  color("#e8d5b0") b(8, 22, 32, 53, xb, xb + 4);                       // composants sous la P4
  if (bloc5) color("#e8d5b0") b(25.3, 27.8, 43, 50, xb, xb + 7);         // C1, à côté de la barrette
  color("#222") b(4.37, 23.36, 10.97, 27.86, x2 - 12.6, x2 - 11);      // shield
  color("#222") b(4.4, 23.3, 11, 27.8, x2 - 12.6 - shield_h, x2 - 12.6);
  color("#222") b(7.5, 20.2, 22.4, 27.5, x2 - 11, x2);
  color("limegreen") b(9.5, 18.2, 14, 22.4, x2 - 11, x2 - 1.5);         // bornier Linky (fixe)
  if (bloc5) color("limegreen") b(3.4, 29.35, 59.7, 69.5, x2 - 10, x2);  // bloc de 5 (volume large)
  else color("orange") b(1.8, 10.6, 60, 68.8, x2 - 10, x2);                 // bornier de la sonde
  color("#e8d5b0") b(2.4, 5, 36, 60, x2 - 3, x2);                      // R3, R4
  if (!bloc5) color("limegreen") b(12, 20.8, 59.7, 69.5, x2 - 10, x2);             // bornier IZAR (volume large)
}
// volume balayé par le montage quand il entre par l'arrière
module glisse() for (k = [0 : 8]) translate([0, 0, -k * 4.5]) pose() maquette();
// la cale prolonge la plaque ; une chute de plaque à trous convient aussi
module cale() cube([cale_h, pcb[0] - .3, pcb[2]]);
module cale_posee() translate([xb, s3 ? y_bas : yh + .1, fond + .1]) rotate([0, -90, 0]) translate([0, 0, 0]) mirror([1, -1, 0]) cale();
module dos_pose() mirror([0, 0, 1]) dos();

/* ---- vue 3D ---- */
ouvert = true;              // true : coque transparente ; false : boîtier fermé
eclate = 0;                 // écart entre le dos, la carte et la coque
module carte_detail() {
  module b(x0, x1, y0, y1, a, z) translate([a, Yb(y1), Zc(x1)]) cube([z - a, y1 - y0, x1 - x0]);
  module axe(x, y, a, h, d) translate([a, Yb(y), Zc(x)]) rotate([0, 90, 0]) cylinder(d = d, h = h, $fn = 20);
  mx = (pcb[0] - 9 * 2.54) / 2; my = (pcb[1] - 23 * 2.54) / 2;
  function X(c) = mx + (c - 1) * 2.54;  function Y(r) = my + (r - 1) * 2.54;
  // plaque à trous
  color("#2e7d4f") difference() {
    b(0, pcb[0], 0, pcb[1], x2, xb);
    for (c = [1 : 10], r = [1 : 24]) axe(X(c), Y(r), x2 - 1, 4, 1);
    for (x = [4, 26.2], y = [2.1, 68.1]) axe(x, y, x2 - 1, 4, 3);
  }
  color("#d9b44a") for (c = [1 : 10], r = [1 : 24]) difference() {
    axe(X(c), Y(r), x2 - .05, 1.7, 1.8); axe(X(c), Y(r), x2 - 1, 4, 1);
  }
  // barrettes et P4
  color("#222") for (c = [2, 9]) b(X(c) - 1.25, X(c) + 1.25, Y(1) - 1.27, Y(20) + 1.27, xb, xb + 8.5);
  color("#222") for (c = [2, 9]) b(X(c) - 1.25, X(c) + 1.25, Y(1) - 1.27, Y(20) + 1.27, xb + 8.5, xb + 11);
  color("#d9b44a") for (c = [2, 9], r = [1 : 20]) axe(X(c), Y(r), xp, .5, 1.5);
  if (s3) {
    color("#1a237e") b(4.6, 25.6, -13.98, 58.82, xb + 11, xp);
    color("#444") b(11, 19, 42, 50, xp, xp + 1);
    color("silver") difference() { b(6.6, 23.6, -s3_h, 1, xp, xp + 13.3); b(9.1, 21.1, -16, -3, xp + 2, xp + 11); }
    color("silver") difference() { b(10.6, 19.6, -s3_h, -6.3, xp - 4.8, xp - 1.6); b(11.3, 18.9, -16, -9, xp - 4.1, xp - 2.3); }
  } else {
    color("#1a237e") b(4.6, 25.6, 1.13, 79.13, xb + 11, xp);
    color("#444") b(10, 20, 26, 36, xp, xp + 1);
    color("silver") difference() { b(7.1, 23.1, 58.9, 79.93, xp, xp + 13.3); b(9.1, 21.1, 68, 81, xp + 2, xp + 11); }
    color("silver") difference() { b(10.6, 19.6, -.27, 7, xp, xp + 3.2); b(11.3, 18.9, -1, 5, xp + .7, xp + 2.5); }
  }
  // module PoE (forme simplifiée)
  pd = s3 ? 1.2 : 18;
  color("#0d47a1") b(4.6, 25.6, pd, pd + 38, xp + 7, xp + 8.6);
  color("#333") b(8, 22, pd + 8, pd + 26, xp + 8.6, xp + poe_h);
  color("#222") for (y = [pd + 2, pd + 35]) b(8, 22, y - 1.2, y + 1.2, xp, xp + 7);
  // petits composants sous la P4 (R1, R2, C1, D1, D2 ; colonnes / lignes du plan)
  module couche(x, y0, y1, d, l, c) {
    color("silver") translate([xb + 1.6, Yb(y1), Zc(x)]) rotate([-90, 0, 0]) cylinder(d = .6, h = y1 - y0, $fn = 12);
    color(c) translate([xb + 1.6, Yb((y0 + y1) / 2) - l/2, Zc(x)]) rotate([-90, 0, 0]) cylinder(d = d, h = l, $fn = 20);
  }
  module h(c0, c1, r, d, l, c) {
    color("silver") translate([xb + 1.6, Yb(Y(r)), Zc(X(c1))]) cylinder(d = .6, h = X(c1) - X(c0), $fn = 12);
    color(c) translate([xb + 1.6, Yb(Y(r)), Zc(X((c0 + c1) / 2)) - l/2]) cylinder(d = d, h = l, $fn = 20);
  }
  if (!bloc5) {
    couche(X(4), Y(12), Y(16), 2.3, 6, "#e0c08a");
    couche(X(8), Y(12), Y(16), 2.3, 6, "#e0c08a");
    couche(X(5), Y(12), Y(16), 1.9, 4, "#d2691e");
    color("silver") translate([xb + 1.6, Yb(Y(19)), Zc(X(8))]) cylinder(d = .6, h = X(8) - X(3), $fn = 12);
    color("#d2691e") translate([xb + 1.6, Yb(Y(19)), Zc(X(5.5)) - 2]) cylinder(d = 1.9, h = 4, $fn = 20);
    color("#f0a030") b(X(6) - 1.2, X(6) + 1.2, Y(11) , Y(13), xb + .5, xb + 4);
  } else {                                                             // positions de gen_plaque_v2.py
    h(4, 8, 10, 2.3, 6, "#e0c08a"); h(4, 8, 11, 1.9, 4, "#d2691e"); h(3, 8, 12, 2.3, 6, "#6ec1e4"); h(5, 8, 13, 1.9, 4, "#d2691e");
    h(3, 8, 14, 1.9, 4, "#d2691e"); h(4, 8, 15, 2.3, 6, "#6ec1e4"); h(5, 8, 21, 1.9, 4, "#d2691e");
    couche(X(7), Y(16), Y(20), 2.3, 6, "#e0c08a"); couche(X(3), Y(16), Y(20), 2.3, 6, "#6ec1e4");
    color("#f0a030") b(X(10) - 1.2, X(10) + 1.2, Y(16), Y(18), xb + .5, xb + 5);
  }
  // shield, son connecteur et la fiche Linky
  color("#222") b(7.5, 20.2, 22.4, 27.5, x2 - 11, x2);
  color("#b71c1c") b(4.37, 23.36, 10.97, 27.86, x2 - 12.6, x2 - 11);
  color("#333") b(8, 13, 17, 22, x2 - 12.6 - 2.5, x2 - 12.6);
  color("#eee") b(16, 20, 14, 18, x2 - 12.6 - 1.6, x2 - 12.6);
  color("limegreen") difference() {
    b(9.7, 17.9, 14.5, 22.4, x2 - 11, x2 - 1.5);
    for (x = [12.08, 15.58]) translate([x2 - 8.5, Yb(18), Zc(x)]) rotate([-90, 0, 0]) cylinder(d = 2.4, h = 6, $fn = 20);
  }
  if (bloc5) for (k = [0 : 4]) {                                       // 3 plots IZAR (vert) et 2 plots sonde (orange)
    x = X(10 - 2 * k);
    color(k < 3 ? "limegreen" : "orange") difference() {
      b(x - 2.5, x + 2.5, 60.5, 68.3, x2 - 9, x2);
      translate([x2 - 3, Yb(69), Zc(x)]) rotate([-90, 0, 0]) cylinder(d = 3, h = 5, $fn = 20);
      axe(x, 64.3, x2 - 9.1, 1.5, 3.2);
    }
    color("silver") axe(x, 64.3, x2 - 8.6, 1, 3);
  }
  else {
  // sonde DS18B20 (facultatif) : bornier, R3, R4
  if (!s3) {
  color("orange") b(2.1, 10.3, 60.5, 68.3, x2 - 9, x2);
  color("silver") for (x = [4.46, 7.96]) axe(x, 64.9, x2 - 9.1, 1, 3);
  for (y = [39.5, 54.7]) color("#6ec1e4") translate([x2 - 1.6, Yb(y) - 3.1, Zc(X(1))]) rotate([-90, 0, 0]) cylinder(d = 2.3, h = 6.2, $fn = 20);
  }
  // bornier à vis IZAR : fils par le bas, vis vers le flanc gauche
  color("limegreen") difference() {
    b(12.3, 20.5, 60.5, 68.3, x2 - 9, x2);
    for (x = [14.62, 18.12]) {
      translate([x2 - 3, Yb(69), Zc(x)]) rotate([-90, 0, 0]) cylinder(d = 3, h = 5, $fn = 20);
      axe(x, 64.9, x2 - 9.1, 1.5, 3.2);
    }
  }
  color("silver") for (x = [14.62, 18.12]) difference() {
    axe(x, 64.9, x2 - 8.6, 1.5, 3);
    translate([x2 - 8.7, Yb(64.9) - 1.6, Zc(x) - .4]) cube([.8, 3.2, .8]);
  }
  }
}
module vue() {
  translate([0, 0, -eclate]) color("#90a4ae") dos_pose();
  pose() carte_detail();
  color("#e8b04a") cale_posee();
  translate([0, 0, eclate * 1.6]) if (ouvert) color("#cfd8dc", .25) coque(); else color("#eceff1") coque();
}

if (piece == "coque") translate([0, Hb, prof - P]) rotate([180, 0, 0]) coque();
else if (piece == "dos") dos();
else if (piece == "cale") cale();
else if (piece == "interf_cale") intersection() { pose() maquette(); cale_posee(); }
else if (piece == "interference") intersection() { union() { coque(); translate([0, 0, -.01]) dos_pose(); } union() { pose() maquette(); cale_posee(); } }
else if (piece == "interf_insertion") intersection() { coque(); glisse(); }
else if (piece == "interf_verrou") intersection() {        // verrou au repos et tiré de 3 mm, hors attache du ressort
  dos_fixe();
  for (d = [0, -3]) translate([0, d, 0]) intersection() { verrou(); translate([0, -20, -1]) cube([L, yc + (d < 0 ? 1.6 : 31), 30]); }
}
else if (piece == "interf_cale2") intersection() { union() { coque(); translate([0, 0, -.01]) dos_pose(); } cale_posee(); }
else if (piece == "interf_dos") intersection() { coque(); translate([0, 0, -.01]) dos_pose(); }
else vue();
