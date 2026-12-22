// Boîtier rail DIN 3 modules, plaque 10x24 double face montée SUR LA TRANCHE
// x : largeur, y : bas -> haut du tableau, z : rail -> façade (z = 0 : dos du corps)
// Repère de la plaque : bx = 0 .. 30,2 (vue face 1), by = 0 (haut) .. 70,2 ; voir gen_double_face.py

piece = "assemblage";   // corps | couvercle | platine | loquet | assemblage | vue

plaque = 1;             // 1 : plaque_10x24_double_face.svg ; 2 : plaque_v2.svg (seul le corps change ; `vue` montre la 1)
decal_born = plaque == 2 ? 2.54 : 0;    // borniers IZAR et sonde un cran vers le fond du boîtier

/* ---- mesures ---- */
pcb   = [30.2, 70.2, 1.6];
poe_h = 17.8;           // point le plus haut du module PoE au-dessus de la P4 (estimé sur photo : 17,6)
shield_h = 4.3;         // point le plus haut du shield, à partir de 12,6 mm de la plaque (estimé sur photo : 4,1)
d_cable = 7;            // passages des câbles Linky et IZAR
clip  = 0.5;            // couvercle : prise des clips dans la gorge ; 0,4 = plus souple, 0,55 = plus dur
jeu_c = 0.1;            // couvercle : jeu de chaque côté dans le corps
jeu_h = 0.15;           // couvercle : jeu en haut et en bas ; 0,05 = plus serré, 0,3 = plus libre
/* ----------------- */

L = 54; e = 1.8; fond = 2.4; couv = 2; jeu = 0.25;
Hb = 85.6;                                   // hauteur extérieure
xb = e + 11 + 1.6 + shield_h + .7 + pcb[2];  // plan de la face 1 ; la face 2 est en xb - 1,6
x2 = xb - pcb[2];
xp = xb + 11 + 1.6;                          // dessus de la P4
corps_z = fond + pcb[0] + .4;                // 33 ; + couvercle 2 + platine 6 = 41 mm du rail
yh = Hb - e - 1;                             // bord haut de la plaque
yc = Hb / 2;
function Yb(y) = yh - y;                     // y de la plaque -> y du boîtier
function Zb(d) = fond + d;                   // distance au bord arrière de la plaque -> z du boîtier
function Zc(x) = fond + pcb[0] - x;          // x de la plaque (vue face 1) -> z : la colonne 1 est côté façade
zp4 = Zb(15.1); ztic = Zc(13.83); zizar = Zc(16.37 + decal_born);
fix = [[L/2 - 13.75, yc + 12], [L/2 + 19, yc + 12], [L/2 - 13.75, yc - 12], [L/2 + 19, yc - 12]];
$fn = 40;
echo(jeu_poe = L - e - (xp + poe_h));

module rbox(d, r = 1.5) linear_extrude(d[2]) offset(r) offset(-r) square([d[0], d[1]]);

// trou oblong : c = centre, d = diamètre, a = longueur en plus selon z ; axe y ou x
module trou_y(c, d, a = 0, h = e + 2) hull() for (k = [-a/2, a/2]) translate([c[0], c[1], c[2] + k]) rotate([-90, 0, 0]) cylinder(d = d, h = h);
module trou_x(c, d, a = 0, h = e + 2) hull() for (k = [-a/2, a/2]) translate([c[0], c[1], c[2] + k]) rotate([0, 90, 0]) cylinder(d = d, h = h);

module corps() {
  gb = Yb(pcb[1]);                           // bord bas de la plaque
  difference() {
    union() {
      difference() {
        rbox([L, Hb, corps_z]);
        translate([e, e, fond]) rbox([L - 2*e, Hb - 2*e, 99], .6);
      }
      // rainures : la plaque glisse depuis la façade ; prise de 2 mm en bas, 1,5 mm en haut
      translate([xb + .15, e - .5, fond - .5]) cube([1.6, gb + 2 - e + .5, pcb[0] - 2]);
      // côté face 2, seulement à l'arrière : l'embase IZAR doit pouvoir passer
      translate([x2 - .15 - 1.6, e - .5, fond - .5]) cube([1.6, gb + 2 - e + .5, Zb(9.2 - decal_born) - fond + .5]);
      translate([x2 - 1.75, e - .5, fond - .5]) cube([xb - x2 + 3.4, gb - .1 - e + .5, Zb(9.2 - decal_born) - fond + .5]); // appui bas arrière
      translate([x2 + .3, e - .5, fond - .5]) cube([xb - x2 + 1.35, gb - .1 - e + .5, pcb[0] - 2]);               // appui bas, du fond à la façade
      translate([xb + .15, yh - 1.5, fond - .5]) cube([1.6, 1.5 + 1.5, pcb[0] - 2]);
      for (z = [[fond - .5, Zb(7.8)], [Zb(19.9), Zb(28)]])
        translate([x2 - .15 - 1.2, yh - 1.5, z[0]]) cube([1.2, 3, z[1] - z[0]]);
    }
    for (p = fix) translate([p[0], p[1], -1]) {
      cylinder(d = 3.3, h = 5);
      translate([0, 0, 1 + fond - 1.4]) cylinder(d1 = 3.3, d2 = 6.4, h = 1.6);
    }
    // bas : RJ45, câble IZAR
    translate([xp - 1, -1, zp4 - 8.5]) cube([15.2, e + 2, 17]);
    trou_y([x2 - 1 - d_cable/2, -1, zizar], d_cable);
    // haut : USB-C (surmoulage de fiche : 12,35 x 6,5 mm au plus), câble Linky
    hull() for (i = [-1, 1], k = [-1, 1]) translate([xp + 1.6 + i * 2.1, Hb - e - 1, zp4 + k * 4.9]) rotate([-90, 0, 0]) cylinder(r = 1.5, h = e + 2);
    trou_y([x2 - 9, Hb - e - 1, ztic], d_cable);
    // gorges de clipsage du couvercle
    for (x = [e - .6, L - e - .01]) translate([x, 14, corps_z - 4.1]) cube([.61, Hb - 28, 1.4]);
    // aération des flancs
    for (x = [-1, L - 3], i = [x < 0 ? 1 : 0 : 7]) translate([x, 18 + i * 6.5, 8]) cube([4, 2.2, 16]);
    // flanc gauche : accès aux 2 vis du bornier IZAR (boîtier sorti du rail)
    trou_x([-1, Yb(64.9), zizar], 5.5, 3.5);                         // bornier au pas de 3,5
  }
}

// section d'une languette, de y0 à Hb - y0
module bout(y0, z, h) translate([0, 0, z]) linear_extrude(h)
  polygon([[e + jeu_c, y0 + .6], [e + jeu_c + .6, y0], [e + jeu_c + 1.6, y0],
           [e + jeu_c + 1.6, Hb - y0], [e + jeu_c + .6, Hb - y0], [e + jeu_c, Hb - y0 - .6]]);
module couvercle() {        // plat, imprimé façade contre le plateau, sans supports
  difference() {
    union() {
      translate([0, 0, corps_z]) rbox([L, Hb, couv]);
      // languettes d'une paroi à l'autre : leurs bouts empêchent le couvercle de coulisser de haut en bas ;
      // bouts amincis vers le fond (entrée facile, dépose en basculant) et coins cassés (congé du corps)
      for (m = [0, 1]) translate([m * L, 0, 0]) mirror([m, 0, 0]) hull() {
        bout(e + jeu_h, corps_z - 1.5, 1.51);
        bout(e + jeu_h + .8, corps_z - 4.5, .01);
      }
      // clips : pente douce à l'entrée, 45° côté façade ; dépassent de `clip` dans la gorge (0,6 mm)
      for (m = [0, 1]) translate([m * L, 0, 0]) mirror([m, 0, 0])
        translate([0, Hb - 20, corps_z]) rotate([90, 0, 0]) linear_extrude(Hb - 40)
          polygon([[e + jeu_c + .3, -2.75 + jeu_c + .3], [e - clip, -2.75 - clip], [e - clip, -2.95 - clip],
                   [e + jeu_c, -4.2], [e + jeu_c + .3, -4.2]]);
      // butées qui bloquent la plaque au fond des rainures
      // et la pincent sur 2 mm
      for (y = [Yb(24), Yb(8)]) difference() {
        translate([x2 - 1.8, y, corps_z - 2.4]) cube([xb - x2 + 3.6, 4, 2.41]);
        translate([x2 - .2, y - 1, corps_z - 9]) cube([xb - x2 + .4, 6, 8.9]);
      }
    }
    for (i = [0 : 7]) translate([xp, 22 + i * 5, corps_z - 1]) cube([L - xp - 6, 1.8, 5]);
    for (y = [-1, Hb - 1.2]) translate([L/2 - 5, y, corps_z - .01]) cube([10, 2.2, .9]);
    // repères : ce que l'on branche en bas / en haut
    translate([xp + 6.6, 3, corps_z + couv - .5]) linear_extrude(1) text("RJ45", 3.4, halign = "center");
    translate([x2 - 6, 3, corps_z + couv - .5]) linear_extrude(1) text("IZAR", 3.4, halign = "center");
    translate([x2 - 6, Hb - 6.6, corps_z + couv - .5]) linear_extrude(1) text("LINKY", 3.4, halign = "center");
    translate([xp + 3, Hb - 6.6, corps_z + couv - .5]) linear_extrude(1) text("USB", 3.4, halign = "center");
  }
}

/* ---- attache de rail DIN 35 mm ----  z = 0 : contre le dos du corps, z = 6 : face du rail */
P = 6; can = 3.4; lx = 16;
platine_l = 46;
module platine() {
  x0 = (L - platine_l) / 2;
  difference() {
    union() {
      translate([x0, yc - 42, 0]) rbox([platine_l, 70, P]);
      // crochet fixe haut : le rail (1 mm) passe dessous, lèvre à 45°
      translate([x0 + 3, yc + 17.7, P - .01]) rotate([90, 0, 90]) linear_extrude(platine_l - 6)
        polygon([[0, 0], [6, 0], [6, 4.8], [-2.2, 4.8], [-2.2, 3.6], [0, 1.4]]);
    }
    // couloir du loquet, ouvert côté corps
    translate([L/2 - lx/2 - jeu, yc - 43, -1]) cube([lx + 2*jeu, 63, can + 1]);
    // fenêtre du crochet mobile
    translate([L/2 - lx/2 - jeu, yc - 43, -1]) cube([lx + 2*jeu, 43 - 14.5, P + 2]);
    for (p = fix) translate([p[0], p[1], -1]) cylinder(d = 2.6, h = P + .2);
  }
  translate([L/2, yc + 14.5, 0]) cylinder(d = 4, h = can + .1);   // pion du ressort (0,6 mm de précontrainte)
  // pontet qui retient le loquet côté rail, sous la lèvre du rail
  translate([L/2 - lx/2 - 2, yc - 40, can + .2]) cube([lx + 4, 8, P - can - .2]);
}
module loquet() {           // à plat, crochet vers le haut
  w = lx; t = 3;
  translate([L/2, yc, 0]) {
    // corps glissant, dépasse de 3 mm sous le boîtier
    translate([-w/2, -47.8, 0]) cube([w, 36.8, t]);
    // crochet mobile : bord à y = -17,7, lèvre de 2,2 mm, rampe d'encliquetage
    translate([-w/2, -17.7, t - .01]) rotate([90, 0, 90]) linear_extrude(w)
      polygon([[0, 0], [-6, 0], [-6, P - t + 1.6], [0, P - t + 5.4], [2.2, P - t + 3.6], [0, P - t + 1.4]]);
    // ressort en traction (lames de 1 mm), accroché au pion de la platine :
    // il tire le crochet vers le rail
    for (i = [0 : 3]) translate([-w/2, -8 + i * 4.8, 0]) cube([w, 1, t]);
    for (i = [0 : 4]) translate([i % 2 ? w/2 - 2 : -w/2, -12.8 + i * 4.8, 0]) cube([2, 5.8, t]);
    difference() {
      translate([-w/2, 10.4, 0]) cube([w, 7, t]);
      translate([0, 13.9, -1]) cylinder(d = 4.4, h = 9);
    }
  }
}
module loquet_perce() difference() {
  loquet();
  translate([L/2 - 3.5, yc - 46.3, -1]) cube([7, 1.6, 9]);     // prise du tournevis
}

module maquette() {
  // b(...) : boîte donnée en cotes plaque, de a à z selon x du boîtier
  module b(x0, x1, y0, y1, a, z) translate([a, Yb(y1), Zc(x1)]) cube([z - a, y1 - y0, x1 - x0]);
  color("#c9a86a") b(0, pcb[0], 0, pcb[1], x2, xb);
  color("#333") for (x = [6.21, 23.99]) b(x - 1.25, x + 1.25, 4.6, 55.5, xb, xb + 11);
  color("#246") b(4.6, 25.6, 1.13, 79.13, xb + 11, xp);
  color("silver") b(7.1, 23.1, 58.9, 79.93, xp, xp + 13.3);
  color("silver") b(10.6, 19.6, -.27, 7, xp, xp + 3.2);
  color("orange", .5) b(4.6, 25.6, 18, 56, xp, xp + poe_h);
  color("#e8d5b0") b(8, 22, 32, 53, xb, xb + 4);                       // composants sous la P4
  color("#222") b(4.37, 23.36, 10.97, 27.86, x2 - 12.6, x2 - 11);      // shield
  color("#222") b(4.4, 23.3, 11, 27.8, x2 - 12.6 - shield_h, x2 - 12.6);
  color("#222") b(7.5, 20.2, 22.4, 27.5, x2 - 11, x2);
  color("limegreen") b(9.5, 18.2, 14, 22.4, x2 - 11, x2 - 1.5);         // bornier Linky (fixe)
  color("orange") b(1.8 + decal_born, 10.6 + decal_born, 60, 68.8, x2 - 10, x2);                 // bornier de la sonde
  color("#e8d5b0") b(2.4, 5, 36, 60, x2 - 3, x2);                      // R3, R4
  color("limegreen") b(12 + decal_born, 20.8 + decal_born, 59.7, 69.5, x2 - 10, x2);             // bornier IZAR (volume large)
}
// volume balayé par le montage quand il glisse depuis la façade
module glisse() for (k = [0 : 8]) translate([0, 0, k * 4.5]) maquette();

/* ---- vue 3D : carte détaillée dans le boîtier ouvert ---- */
ouvert = true;              // true : façade et flancs transparents ; false : boîtier fermé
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
  color("#1a237e") b(4.6, 25.6, 1.13, 79.13, xb + 11, xp);
  color("#d9b44a") for (c = [2, 9], r = [1 : 20]) axe(X(c), Y(r), xp, .5, 1.5);
  color("#444") b(10, 20, 26, 36, xp, xp + 1);
  color("silver") difference() { b(7.1, 23.1, 58.9, 79.93, xp, xp + 13.3); b(9.1, 21.1, 68, 81, xp + 2, xp + 11); }
  color("silver") difference() { b(10.6, 19.6, -.27, 7, xp, xp + 3.2); b(11.3, 18.9, -1, 5, xp + .7, xp + 2.5); }
  // module PoE (forme simplifiée)
  color("#0d47a1") b(4.6, 25.6, 18, 56, xp + 7, xp + 8.6);
  color("#333") b(8, 22, 26, 44, xp + 8.6, xp + poe_h);
  color("#222") for (y = [20, 53]) b(8, 22, y - 1.2, y + 1.2, xp, xp + 7);
  // petits composants sous la P4 (R1, R2, C1, D1, D2 ; colonnes / lignes du plan)
  module couche(x, y0, y1, d, l, c) {
    color("silver") translate([xb + 1.6, Yb(y1), Zc(x)]) rotate([-90, 0, 0]) cylinder(d = .6, h = y1 - y0, $fn = 12);
    color(c) translate([xb + 1.6, Yb((y0 + y1) / 2) - l/2, Zc(x)]) rotate([-90, 0, 0]) cylinder(d = d, h = l, $fn = 20);
  }
  couche(X(4), Y(12), Y(16), 2.3, 6, "#e0c08a");
  couche(X(8), Y(12), Y(16), 2.3, 6, "#e0c08a");
  couche(X(5), Y(12), Y(16), 1.9, 4, "#d2691e");
  color("silver") translate([xb + 1.6, Yb(Y(19)), Zc(X(8))]) cylinder(d = .6, h = X(8) - X(3), $fn = 12);
  color("#d2691e") translate([xb + 1.6, Yb(Y(19)), Zc(X(5.5)) - 2]) cylinder(d = 1.9, h = 4, $fn = 20);
  color("#f0a030") b(X(6) - 1.2, X(6) + 1.2, Y(11) , Y(13), xb + .5, xb + 4);
  // shield, son connecteur et la fiche Linky
  color("#222") b(7.5, 20.2, 22.4, 27.5, x2 - 11, x2);
  color("#b71c1c") b(4.37, 23.36, 10.97, 27.86, x2 - 12.6, x2 - 11);
  color("#333") b(8, 13, 17, 22, x2 - 12.6 - 2.5, x2 - 12.6);
  color("#eee") b(16, 20, 14, 18, x2 - 12.6 - 1.6, x2 - 12.6);
  color("limegreen") difference() {
    b(9.7, 17.9, 14.5, 22.4, x2 - 11, x2 - 1.5);
    for (x = [12.08, 15.58]) translate([x2 - 8.5, Yb(18), Zc(x)]) rotate([-90, 0, 0]) cylinder(d = 2.4, h = 6, $fn = 20);
  }
  // sonde DS18B20 (facultatif) : bornier, R3, R4
  color("orange") b(2.1, 10.3, 60.5, 68.3, x2 - 9, x2);
  color("silver") for (x = [4.46, 7.96]) axe(x, 64.9, x2 - 9.1, 1, 3);
  for (y = [39.5, 54.7]) color("#6ec1e4") translate([x2 - 1.6, Yb(y) - 3.1, Zc(X(1))]) rotate([-90, 0, 0]) cylinder(d = 2.3, h = 6.2, $fn = 20);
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
module vue() {
  carte_detail();
  translate([0, 0, -.01]) mirror([0, 0, 1]) { color("#90a4ae") platine(); color("tomato") loquet_perce(); }
  if (ouvert) { color("#cfd8dc", .22) corps(); }
  else { color("#eceff1") corps(); color("#cfd8dc") couvercle(); }
}

if (piece == "corps") corps();
else if (piece == "couvercle") translate([0, Hb, corps_z + couv]) rotate([180, 0, 0]) couvercle();
else if (piece == "platine") platine();
else if (piece == "loquet") loquet_perce();
else if (piece == "vue") vue();
else if (piece == "interference") intersection() { union() { corps(); couvercle(); } maquette(); }
else if (piece == "interf_clip") intersection() { corps(); couvercle(); }
else if (piece == "interf_insertion") intersection() { corps(); glisse(); }
else {
  color("#ddd") corps();
  maquette();
  translate([0, 0, 30]) color("#eee", .9) couvercle();
  translate([0, 0, -18]) mirror([0, 0, 1]) { color("#bbb") platine(); color("tomato") loquet_perce(); }
}
