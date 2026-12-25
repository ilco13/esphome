// Boîtier rail DIN 3 modules, version « sur la tranche » : un bac imprimé couché sur son flanc droit, un couvercle plat
// pris dans une rainure en queue d'aronde sur tout son tour (il se pose par le côté puis coulisse de 10 mm), et une ancre
// qui ferme le fond et tient le câble du bas par un collier. En haut, le câble passe par un trou rond, collier dans le bac.
// Aucun support, aucune vis. Mêmes pièces pour P4 + plaque V2 et S3 + plaque V1.
// x : largeur (0 = couvercle), y : bas -> haut du tableau, z : rail -> façade (z = 0 : face du rail)
piece = "vue";          // bac | couvercle | ancre | essai_rail | vue

/* ---- mesures ---- */
prof     = 65;          // du rail à la façade du nez (supposé)
nez_h    = 44.6;        // hauteur du nez (découpe du plastron : 45 mm au moins)
shield_h = 4.3;         // hauteur du shield (estimée sur photo)
poe_h    = 17.8;        // hauteur du module PoE au-dessus de la carte (estimée) ; ne sert qu'au contrôle ci-dessous
d_cable  = 6.1;         // diamètre de la gaine (mesuré), la même en haut et en bas
jeu_cable = .4;         // jeu d'enfilage de la gaine
eth_l    = 14;          // ouverture Ethernet, largeur (x)
eth_h    = 17;          // ouverture Ethernet, hauteur (z)
/* ---- jeux et ressort ---- */
jeu_v  = .5;            // autour de la coulisse de verrouillage imprimée en place
lame   = 1.5;           // épaisseur des 3 lames du ressort aux racines
lame_m = .85;           // et en leur milieu
course = 3.2;           // butée de fin de course de la coulisse
pre    = 1.3;           // précontrainte de la coulisse
jeu_c  = .2;            // glissement du couvercle
serre_c = .25;          // arêtes en rampe du couvercle : elles prennent le jeu sur les derniers millimètres (0,05 d'écrasement)
jeu_d  = .1;            // jeu du couvercle au dos
prise_c = 1.9;          // prise des rainures en queue d'aronde du couvercle (1,65 une fois le jeu retiré)
cran_h = 1.8;           // hauteur des crans du couvercle (prise 1,7 derrière la façade)
pas    = 10;            // course du couvercle : il se pose par le côté à cette distance, puis coulisse
lang_l = 26;            // largeur de la languette souple du couvercle
aile_l = 30;            // largeur de l'aile qui retient la carte, soudée au flanc et à la paroi du nez
aile_e = 1.8;           // et son épaisseur
jeu_a  = .2;            // jeu de l'ancre dans son encoche
pince  = .5;            // ouverture des mâchoires de l'ancre au repos : la paroi (1,05) les écarte de 0,55, elles la pincent
feuil  = 3.2;           // avancée des feuillures, l'appui sous le bord du couvercle
saillie = 7.7;           // hauteur de l'ancre depuis le dehors
/* ------------------------- */

L = 54; haut = 90; e = 1.8; ef = 1.6; ec = 2.2;         // hors tout, parois, flanc droit, couvercle
ep = 37.5; zi = 35.6; yc = 42.8;                        // épaulement, son intérieur, axe du rail
y0 = yc - nez_h/2; y1 = yc + nez_h/2;
x2 = ec + .55 + shield_h + 1.6 + 11; xb = x2 + 1.6; xp = xb + 12.6;     // faces de la plaque à trous, dessus de la carte
ch = 30; ym = yc - 17.3 + pre;                                    // début de la coulisse ; crochet mobile
yi = -1.7; ep_d = 2; yd = yi - ep_d;                    // dessous, descendu sous les prises de la S3 : intérieur, épaisseur, extérieur
zb = 19.3; zh = 21.2; xc = 14.6; d_trou = d_cable + jeu_cable;   // axes des câbles, face au milieu des borniers (b : bas, h : haut) ; trous
xt = xc + d_cable/2 + 2.5; tun_x = 2.6; xf = xt + tun_x + 1.8;   // tunnel du collier du haut et dos du bloc
an = 7; aw = 11.2; ag = 1.2; pa = 2; xa = xc + .15;     // ancre : demi-largeurs du col (étroite, large côté tête du collier), gorge, paroi
za1 = zb - an - ag - jeu_a; za2 = zb + aw + ag + jeu_a; // passage de l'ancre
zn = ep + pas + .4;                                     // début des joues du nez
$fn = 48;
echo(jeu_poe = L - ef - (xp + poe_h));

// extrusions d'un dessin 2D : ex(x, l) dessin en (y, z) ; ey(y, l) en (x, z) ; ez(z, l) en (x, y)
module ex(x, l) translate([x, 0, 0]) multmatrix([[0, 0, 1, 0], [1, 0, 0, 0], [0, 1, 0, 0]]) linear_extrude(l) children();
module ey(y, l) translate([0, y + l, 0]) rotate([90, 0, 0]) linear_extrude(l) children();
module ez(z, l) translate([0, 0, z]) linear_extrude(l) children();
module r(a, b) translate(a) square([b[0] - a[0], b[1] - a[1]]);          // rectangle de coin à coin
module rc(w, h, c) translate(c) square([w, h], center = true);
module arr(r) offset(r) offset(-r) children();
module coin4(w, h, c, b, t) translate(c) hull() {                        // rectangle, rayons bas b et haut t (0 = vif)
  for (s = [-1, 1]) { if (b) translate([s*(w/2 - b), -h/2 + b]) circle(b); else translate([s*(w/2 - .005), -h/2 + .005]) square(.01, center = true);
                      if (t) translate([s*(w/2 - t),  h/2 - t]) circle(t); else translate([s*(w/2 - .005),  h/2 - .005]) square(.01, center = true); } }

/* ---- bac ---- */
module profil() { coin4(haut - yd, ep, [(haut + yd)/2, ep/2], 1, 1.5); coin4(nez_h, prof - ep + 5, [yc, (prof + ep - 5)/2], 0, 1.5); }
module galbe(y) { g = lame/2; m = lame_m/2;                                // lame épaisse aux racines, fine au milieu
  h = [[g + .45, 5.2], [g + .4, 5.5], [g, 6.1], [.84*g, 9.95], [.65*g, 13.95], [m, 16.45], [m, 23.45], [.65*g, 25.95], [.84*g, 29.95], [g, 33.8], [g + .4, 34.4], [g + .4, 35]];
  polygon(concat([for (p = h) [y - p[0], p[1]]], [for (i = [len(h) - 1 : -1 : 0]) [y + h[i][0], h[i][1]]])); }
module coulisse() {
  ex(ch + jeu_v, L - ch - jeu_v) { rc(42.8 - yd, 4 - 2*jeu_v, [12.6 + yd/2, 4]);       // crochet à retenue presque plate
    polygon([[ym - 5.8, 3], [ym, 3], [ym, -1.2], [ym + 1.4, -1.5], [ym + 1.4, -2.3], [ym - 2.6, -5.5], [ym - 5.8, -5.5]]); }
  ex(L - 6.3, 6.3) { for (y = [6.5, 9.15, 11.8]) galbe(y); rc(12.4, 2, [7.7, 35.4]); }  // lames du ressort et leur ancrage
}
module appuis() {                                       // la plaque n'est touchée que sur ses bords sans soudure
  // deux joues jumelles, arrière et avant, du flanc au dessous : appui et butée du bas ; une voûte à 45° enjambe le ressort
  for (z = [[6, 7.4], [33.2, 35.8]]) ez(z[0], z[1] - z[0])
    polygon([[xb, z[0] < 20 ? 36 : 19], [L - 1, z[0] < 20 ? 36 : 19], [L - 1, 14], [46.8, 14], [40.3, 7.5], [46.8, 1], [L - 1, 1], [L - 1, yi - .5], [x2 - 1.8, yi - .5], [x2 - 1.8, 12.9], [xb, 12.9]]);
  ey(yi - .5, 13.4 - yi) r([x2 - 1.8, 1.9], [ch, 7.4]);                    // la joue arrière est pleine jusqu'au dos, avant la coulisse
  // deux montants arrière de même profil, à lèvre courte ; celui du haut rejoint la butée, sans fente
  for (y = [[35, 5], [78, 6.2]]) ey(y[0], y[1]) polygon([[L - 1, 1.5], [L - 1, 7], [xb, 7], [xb, 4.7], [x2 - .15, 4.7], [x2 - .75, 5.3], [x2 - 2.9, 5.3], [x2 - 6.7, 1.5]]);
  ex(xb, L - 1 - xb) r([78, 33.2], [haut - 1, 35.8]);                                              // montant avant du haut
  ex(x2 - 1.8, L + .8 - x2) { r([84, 1.5], [haut - 1, 7]); r([84, 33.2], [haut - 1, 35.8]); }       // butées du haut : effort des fiches
  // aile large soudée au flanc et à la paroi du nez sur toute sa hauteur ; crochet court sur son bord libre
  ex(x2 - 4.2, L - 1 - x2 + 4.2) rc(aile_l + 1, aile_e, [y0 + e + (aile_l - 1)/2, 35.9 + aile_e/2]);
  ey(y0 + e + aile_l - 10, 10) polygon([[x2 - 4.2, 36], [x2 - 1.4, 34.35], [x2 - .25, 35.5], [x2 - .25, 36]]);
}
// feuillure : appui à 45° sous le bord du couvercle, depuis la paroi y, vers s
module feuillure(y, s, p) polygon([[ec, y - .2*s], [ec + 1.4 + p, y - .2*s], [ec + 1.2, y + p*s], [ec, y + p*s]]);
module bac() {
  difference() {
    union() {
      difference() {
        union() {
          difference() {
            ex(ec, L - ec) profil();
            ex(ec - 1, L - ef - ec + 1) { r([yi, 2], [haut - e, zi]); r([y0 + e, zi - 1], [y1 - e, prof - 2]); }
          }
          difference() {                                                 // cadre et glissière du couvercle
            ex(0, ec + .01) coin4(haut - yd, ep, [(haut + yd)/2, ep/2], 1, 1.5);
            hull() { ex(-.01, .001) r([yi + prise_c, 2 + prise_c], [haut - e - prise_c, 44]); ex(ec + .02, .001) r([yi, 2], [haut - e, 44]); }
          }
          difference() {                                                 // joues du nez, même queue d'aronde
            intersection() { ex(0, ec + .01) coin4(nez_h, prof - ep + 5, [yc, (prof + ep - 5)/2], 0, 1.5); ex(-1, 5) r([y0 - 1, zn], [y1 + 1, prof + 1]); }
            hull() { ex(-.01, .001) r([y0 + e + prise_c, zn - 1], [y1 - e - prise_c, prof + 1]); ex(ec + .02, .001) r([y0 + e, zn - 1], [y1 - e, prof + 1]); }
          }
          // feuillures : appui du bord du couvercle, elles ferment le jour
          for (z = [[1.9, 17.2], [25.2, 35.7]]) ez(z[0], z[1] - z[0]) feuillure(haut - e, -1, feuil);       // en haut, de part et d'autre du collier
          for (z = [[1.9, 8.8], [za2 + .2, 35.7]]) ez(z[0], z[1] - z[0]) feuillure(yi, 1, feuil);            // en bas, hors du passage de l'ancre et de la S3
          ey(yi - .2, haut - e - yi + .4) polygon([[ec, 1.8], [ec + 3.6, 1.8], [ec + 1.2, 4.2], [ec, 4.2]]);  // au dos
          ez(37, prof - 1.8 - 37) for (q = [[y0 + e, 1], [y1 - e, -1]]) polygon([[ec, q[0] - .2*q[1]], [ec + 4.2, q[0] - .2*q[1]], [ec + 1.2, q[0] + 2.8*q[1]], [ec, q[0] + 2.8*q[1]]]);
        }
        ey(yd - 1, ep_d + 2) rc(eth_l, eth_h, [40.5, 20.1]);               // dessous : fiche Ethernet, rectangle à angles vifs
        // encoche de l'ancre du bas : la paroi y forme une languette qui entre dans la gorge de l'ancre
        ex(-1, xa + 1) { r([yd - 1, za1], [yd + .95, za2]); r([yd + .5, zb - an - jeu_a], [yd + pa + .6, zb + aw + jeu_a]); }
        ex(-1, ec + 1.02) r([yd + pa, za1], [yd + pa + 5, za2]);
        ey(yd - 1, 4) translate([xc, zb]) circle(d = d_trou);              // trou du câble, moitié côté bac
        ey(yd + 1.1, 2) r([xa - 1, zb - 6], [20.6, zb + 6]);               // creux où tourne le collier
        ey(haut - e - .1, e + 1) for (i = [0 : 4]) rc(9, 2.2, [46.6, 9 + i*5.5]);   // ouïes ; pas de passage USB
        ex(L - ef - .1, ef + 1) for (i = [0 : 6]) rc(2.2, 18, [40 + i*32/6, 20]);                                             // ouïes du flanc
      }
      // crochet fixe du rail, à retenue plate
      ex(12, L - 12) polygon([[yc + 17.7, 1], [yc + 23.7, 1], [yc + 23.7, -4.6], [yc + 16.2, -4.6], [yc + 15.1, -3.6], [yc + 15.1, -1.65], [yc + 17.7, -1.3]]);
    }
    ex(ch, L) { rc(35.6 - yd, 4, [(33.6 + yd)/2, 4]); rc(6.4 + course, 4, [ym - 2.6 - course/2, 1]); }        // place de la coulisse et de son crochet
    ex(L - 6.3, 7) rc(12.1, 28.5, [7.55, 20.15]);                // fenêtre des lames
  }
}
module bac_complet() difference() {
  union() {
    difference() { bac(); ez(zh - 9.5, 19) polygon([[5.1, haut - 1.9], [5.1, haut - 1.8], [5.9, haut - 1], [xf, haut - 1], [xf, haut - 1.9]]); }   // creux dans la paroi du haut : le collier y tourne sans buter
    appuis();
    coulisse();
    // ancrage du collier du haut : bloc massif derrière la gaine, dos à 45° pour s'imprimer seul
    hull() { for (q = [[.91, 5.1], [6, 0]]) ey(haut - q[0], .01) polygon([[xc + 1.5, zh - 3], [xc + 2.5, zh - 4], [xf + q[1], zh - 4], [xf + q[1], zh + 4], [xc + 2.5, zh + 4], [xc + 1.5, zh + 3]]); }
  }
  // prise du tournevis plat (7 x 3, évasée), à côté de la fiche Ethernet
  ez(2, 5) rc(7, 3, [48.5, yd - 4.9]);
  hull() { ez(4.8, .001) rc(7, 3, [48.5, yd - 4.9]); ez(5.52, .001) rc(8.4, 4.4, [48.5, yd - 4.9]); }
  // tunnel fermé du collier du haut, entrées évasées ; le collier s'enfile avant la carte
  ez(zh - 6, 12) rc(tun_x, 4, [xt + tun_x/2, haut - 3]);
  for (k = [-1, 1]) hull() { ez(zh + k*4.02, .001) rc(tun_x + 2.04, 4, [xt + tun_x/2, haut - 3]); ez(zh + k*3, .001) rc(tun_x, 4, [xt + tun_x/2, haut - 3]); }
  ey(haut - 6.1, 7.1) translate([xc, zh]) circle(d = d_trou);               // trou rond et berceau d'un seul trait
  ez(prof - 1.3, 2) rc(5, 14, [ec + .9, yc]);                            // encoche d'ongle
}

/* ---- couvercle : plaque plate, queues d'aronde au dos, et en haut, en bas et au nez sur la dernière course ---- */
module couvercle() {
  g = ec; k = prise_c; zd = 2 + prise_c + jeu_d;
  yb = yi + prise_c + jeu_c; yh = haut - e - prise_c - jeu_c; nb = y0 + e + prise_c + jeu_c; nh = y1 - e - prise_c - jeu_c;
  // arête en rampe sur une queue d'aronde : rien au début, serre_c à l'avant ; t(x) = bord de la queue
  module arete(y, d, z) { module p(h) polygon([for (q = [[.8, -.1], [.8, 0], [1.4, h], [1.8, 0], [1.8, -.1]]) [q[0], y + d*(k*q[0]/g + q[1])]]);
    hull() { ez(z - 4.8, .001) p(.01); ez(z - 1.8, .001) p(serre_c); } ez(z - 1.8, 1.5) p(serre_c); }
  module queue(y, d) polygon([[0, y], [g, y + d*k], [g, y - d], [0, y - d]]);
  difference() {
    union() {
      ex(0, g) { r([yb, zd], [yh, ep]); r([nb, ep - 1], [nh, prof]); }
      ey(yb, yh - yb) polygon([[0, zd], [g, zd - k], [g, zd + 1], [0, zd + 1]]);
      ez(ep - pas + .4, pas - .4) queue(yh, 1);
      ez(za2 + .2, ep - za2 - .2) queue(yb, -1);
      ez(prof - pas + .4, pas - .4) { queue(nb, -1); queue(nh, 1); }
      arete(yh, 1, ep); arete(yb, -1, ep); arete(nb, -1, prof); arete(nh, 1, prof);
      // deux petites bosses au dos : le couvercle fermé y reste en appui
      for (y = [10, 74]) ey(y, 1.2) polygon([[.8, zd - k*.8/g + .1], [.8, zd - k*.8/g], [1.4, zd - k*1.4/g - jeu_d - .05], [1.8, zd - k*1.8/g], [1.8, zd - k*1.8/g + .1]]);
      // crans : entrée en pente douce ; retenue à 6° qui tire le couvercle vers le rail et prend le jeu
      for (k = [0, lang_l - 6]) ey(yc - lang_l/2 + .5 + k, 5) polygon([[g - .3, prof - 6.2], [g + cran_h, prof - 2.9], [g + cran_h, prof - 2.2], [g, prof - 2.01], [g - .3, prof - 2.01]]);
    }
    ex(-1, 5) for (s = [-1, 1]) rc(.8, prof - 32, [yc + s*(lang_l/2 + .4), (prof + 34)/2]);      // deux fentes : languette souple
    ex(-.2, .7) for (i = [0 : 2]) hull() for (s = [-12, 12]) translate([yc + s, prof - 16 + i*4]) circle(d = 1.4);                // stries
  }
}

/* ---- ancre du câble du bas : se glisse par le côté après la carte, bloquée par le couvercle ---- */
// profil constant imprimé debout : deux mâchoires souples (bras de 4,7, ép. 1) pincent la paroi contre la plaque, sur toute la longueur
module ancre() {
  a = .1; xi = ec; xe = xc + .05; t = xc - d_cable/2 - 5.1; b = yd;
  z1 = zb - 7.2; z2 = zb + 11.4; r1 = z1 + 4.5; r2 = z2 - 4.5;             // bords de l'encoche du bac, racines des mâchoires
  hp = .95 + pince; tg = tan(20);                                          // hauteur de la mâchoire au bord de la paroi, sa pente
  difference() {
    union() {
      ex(a, xe - a) difference() {
        r([b, z1 - 1.05], [b + 2.65, z2 + 1.05]);
        for (q = [[z1, 1, r1], [z2, -1, r2]]) {                           // q : bord, sens vers le milieu, racine
          polygon([[b + .95, q[0] - 3*q[1]], [b + .95, q[0] + .6*q[1]], [b + 1, q[0] + .6*q[1]], [b + 1, q[2] - .32*q[1]], [b + 1.65, q[2] - .32*q[1]], [b + 1.65, q[0] + .65*q[1]], [b + hp - .25*tg, q[0] + .25*q[1]], [b + hp + .95*tg, q[0] - .95*q[1]], [b + 9, q[0] - .95*q[1]], [b + 9, q[0] - 3*q[1]]]);
          translate([b + 1.325, q[2] - .325*q[1]]) circle(d = .65); }
      }
      // renfort au dos des mâchoires : elles butent dessus si l'on tire fort sur le câble
      ex(a, 5.6 - a) r([b + 3.05, z1 - .95], [b + 3.75, z2 + .95]);
      ex(a, 5.6 - a) r([b + 2.6, r1], [b + 3.75, r2]);
      hull() { ex(xi, 3.4) r([b + 3.7, z1 - .95], [b + 3.75, z2 + .95]); ex(xi + .9, 2.5) r([b + 3.7, z1 - .95], [b + 4.65, z2 + .95]); }
      // bloc massif du collier : bute derrière le couvercle, dos à 45° au-dessus de la butée
      intersection() {
        ey(b + 2, saillie - 2) polygon([[xi, zb - 4], [xc - 2.5, zb - 4], [xc - 1.5, zb - 3], [xc - 1.5, zb + 3], [xc - 2.5, zb + 4], [xi, zb + 4]]);
        ez(zb - 5, 10) polygon([[xi, b], [xi, b + 4.65], [xi + saillie - 4.65, b + saillie], [xc, b + saillie], [xc, b]]);
        union() { ez(r1, 10) r([0, b], [xc, b + 9]); ez(0, 40) r([0, b + 3.05], [xc, b + 9]); }
      }
    }
    // entrée évasée du bout qui passe en premier
    for (q = [[z1, 1], [z2, -1]]) hull() {
      ex(xe - 2, .001) polygon([[b + .95, q[0] - 1.6*q[1]], [b + .95, q[0] + .5*q[1]], [b + hp - .5*tg, q[0] + .5*q[1]], [b + hp + 1.6*tg, q[0] - 1.6*q[1]]]);
      ex(xe + .01, .001) polygon([[b + .65, q[0] - 1.6*q[1]], [b + .65, q[0] + .5*q[1]], [b + hp + .6 - .5*tg, q[0] + .5*q[1]], [b + hp + .6 + 1.6*tg, q[0] - 1.6*q[1]]]); }
    ey(b + 3.05, 3.7) r([t, zb - 5], [t + 2.6, zb + 5]);                   // tunnel fermé du collier
    ey(b - 1, 12) translate([xc, zb]) circle(d = d_trou);                  // demi-rond du câble
  }
}

/* ---- pièces orientées pour l'impression ---- */
module bac_imp() multmatrix([[0, -1, 0, (haut + yd)/2 - 1], [0, 0, 1, -29.75], [-1, 0, 0, L]]) bac_complet();
if (piece == "bac") bac_imp();
else if (piece == "couvercle") multmatrix([[0, 1, 0, -(haut + yd)/2], [0, 0, 1, -30], [1, 0, 0, 0]]) couvercle();
else if (piece == "ancre") multmatrix([[0, 0, -1, 21.4], [0, 1, 0, -yd - saillie/2], [1, 0, 0, -.1]]) ancre();   // debout : la pince travaille dans le plan des couches
else if (piece == "essai_rail") intersection() { bac_imp(); translate([-100, -100, 0]) cube([200, 200, 27]); }   // tranche basse : crochet, verrou, ressort
else { bac_complet(); translate([0, 0, $t*pas]) color("#cfd8dc") couvercle(); color("#c3cad0") ancre(); }
