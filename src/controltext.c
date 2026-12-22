/*
 * controltext.c - the lessons' controls (controltext.h).
 *
 * To translate: a language is one entry of LANGUAGES, in UTF-8; its name
 * is the first line of the game's `language` file. %s in a sweep is one
 * of the four directions, from the hero. R1, X, B and L1 are the gamepad's buttons
 * (docs/controls.md).
 */

#include <stdio.h>
#include <string.h>

#include "controltext.h"
#include "platform.h"
#include "textbox.h"
#include "util.h"

#define TEXT_MAX 512

enum move { MOVE_ATTACK, MOVE_DODGE, MOVE_SHIELD, MOVE_LEFT, MOVE_RIGHT, MOVE_UP, MOVE_DOWN };

/* The lines, and those of a left-handed mouse, which say the same. */
static const struct { const char *key; enum move move; } LINES[] = {
    { "GRAATTAK", MOVE_ATTACK }, { "GRALATT", MOVE_ATTACK }, { "GRADODG", MOVE_DODGE }, { "GRALDOD", MOVE_DODGE },
    { "GRASHIEL", MOVE_SHIELD }, { "GRALSHIE", MOVE_SHIELD }, { "GRAS_L", MOVE_LEFT }, { "GRALS_L", MOVE_LEFT },
    { "GRAS_R", MOVE_RIGHT }, { "GRALS_R", MOVE_RIGHT }, { "GRALUNGE", MOVE_UP }, { "GRALLUN", MOVE_UP },
    { "GRATURN", MOVE_DOWN }, { "GRALTUR", MOVE_DOWN }
};
#define LINE_COUNT ((int)(sizeof(LINES) / sizeof(LINES[0])))

struct moves {
    const char *attack, *dodge, *shield, *sweep;
};
struct language {
    const char *name;
    const char *direction[4];           /* the hero's left and right, ahead, behind */
    struct moves pad, keys, touch;
};

static const struct language LANGUAGES[] = {
    { "English", { "to the hero's LEFT", "to the hero's RIGHT", "the way the hero FACES", "BEHIND the hero" },
      { "Whilst holding down R1, press X ONCE to 'Attack'. The Hero turns to the nearest enemy.",
        "Whilst holding down R1, press B ONCE, and the hero will 'dodge' the attack.",
        "Whilst holding down R1, press and HOLD L1 to shield the oncoming attack.",
        "Whilst holding down R1, sharply flick either stick %s." },
      { "Whilst holding down the SHIFT key, press X ONCE to 'Attack'. The Hero turns to the nearest enemy.",
        "Whilst holding down the SHIFT key, press ESCAPE ONCE, and the hero will 'dodge' the attack.",
        "Whilst holding down the SHIFT key, press and HOLD PAGE DOWN to shield the oncoming attack.",
        "Whilst holding down the SHIFT key, press the arrow key that points %s." },
      { "Whilst holding one finger on the screen, tap ONCE with another where you'd like to 'Attack'.",
        "Whilst holding TWO fingers on the screen, tap ONCE with a third, and the hero will 'dodge' the attack.",
        "Whilst holding TWO fingers on the screen, press and HOLD a third to shield the oncoming attack.",
        "Whilst holding one finger on the screen, sharply swipe another %s." } },
    { "German", { "von der Figur aus nach LINKS", "von der Figur aus nach RECHTS",
                "in BLICKRICHTUNG der Figur", "ENTGEGEN der Blickrichtung" },
      { "Halten Sie R1 gedrückt, und drücken Sie EINMAL X. Die Spielfigur greift den nächsten Gegner an.",
        "Halten Sie R1 gedrückt, und drücken Sie EINMAL B, um dem gegnerischen Angriff auszuweichen.",
        "Halten Sie gleichzeitig R1 und L1 gedrückt, um gegnerische Angriffe mit dem Schild abzuwehren.",
        "Halten Sie R1 gedrückt, und bewegen Sie einen der Sticks ruckartig %s." },
      { "Halten Sie UMSCHALT gedrückt, und drücken Sie EINMAL X. Die Spielfigur greift den nächsten Gegner an.",
        "Halten Sie UMSCHALT gedrückt, und drücken Sie EINMAL ESC, um dem gegnerischen Angriff auszuweichen.",
        "Halten Sie UMSCHALT und BILD AB gedrückt, um Angriffe mit dem Schild abzuwehren.",
        "Halten Sie UMSCHALT gedrückt, und drücken Sie die Pfeiltaste %s." },
      { "Halten Sie einen Finger auf dem Bildschirm, und tippen Sie mit einem zweiten EINMAL in die Angriffsrichtung.",
        "Halten Sie ZWEI Finger auf dem Bildschirm, und tippen Sie EINMAL mit einem dritten, um auszuweichen.",
        "Halten Sie DREI Finger auf dem Bildschirm, um gegnerische Angriffe mit dem Schild abzuwehren.",
        "Halten Sie einen Finger auf dem Bildschirm, und wischen Sie mit einem zweiten %s." } },
    { "French", { "vers la GAUCHE du héros", "vers la DROITE du héros", "DEVANT le héros", "DERRIÈRE le héros" },
      { "En maintenant R1 enfoncé, appuyez UNE FOIS sur X pour attaquer. Le héros se tourne vers l'ennemi le plus proche.",
        "En maintenant R1 enfoncé, appuyez UNE FOIS sur B et le héros esquivera l'attaque.",
        "En maintenant R1 enfoncé, appuyez sur L1 et MAINTENEZ-LE ENFONCÉ pour parer l'attaque.",
        "En maintenant R1 enfoncé, poussez d'un coup sec l'un des sticks %s." },
      { "En maintenant la touche MAJ enfoncée, appuyez UNE FOIS sur X pour attaquer l'ennemi le plus proche.",
        "En maintenant la touche MAJ enfoncée, appuyez UNE FOIS sur ÉCHAP et le héros esquivera l'attaque.",
        "MAINTENEZ les touches MAJ et PAGE SUIVANTE enfoncées pour parer l'attaque.",
        "En maintenant la touche MAJ enfoncée, appuyez sur la flèche dirigée %s." },
      { "En maintenant un doigt sur l'écran, touchez-le UNE FOIS avec un autre du côté où vous voulez attaquer.",
        "En maintenant DEUX doigts sur l'écran, touchez-le UNE FOIS avec un troisième et le héros esquivera l'attaque.",
        "En maintenant DEUX doigts sur l'écran, posez-en un troisième et MAINTENEZ-LE pour parer l'attaque.",
        "En maintenant un doigt sur l'écran, faites glisser rapidement un autre doigt %s." } },
    { "Italian", { "verso la SINISTRA dell'eroe", "verso la DESTRA dell'eroe",
                 "nella direzione in cui GUARDA l'eroe", "ALLE SPALLE dell'eroe" },
      { "Tenendo premuto R1, premi UNA VOLTA X per 'attaccare'. L'eroe si gira verso il nemico più vicino.",
        "Tenendo premuto R1, premi UNA VOLTA B, e l'eroe 'schiverà' l'attacco.",
        "Tenendo premuto R1, premi e TIENI PREMUTO L1 per fermare con lo scudo l'attacco in arrivo.",
        "Tenendo premuto R1, sposta seccamente una delle levette %s." },
      { "Tenendo premuto il tasto MAIUSC, premi UNA VOLTA X per 'attaccare'. L'eroe si gira verso il nemico più vicino.",
        "Tenendo premuto il tasto MAIUSC, premi UNA VOLTA ESC, e l'eroe 'schiverà' l'attacco.",
        "Tenendo premuto il tasto MAIUSC, premi e TIENI PREMUTO PAG GIÙ per fermare con lo scudo l'attacco in arrivo.",
        "Tenendo premuto il tasto MAIUSC, premi la freccia rivolta %s." },
      { "Tenendo un dito sullo schermo, tocca UNA VOLTA con un altro dove intendi 'attaccare'.",
        "Tenendo DUE dita sullo schermo, tocca UNA VOLTA con un terzo, e l'eroe 'schiverà' l'attacco.",
        "Tenendo DUE dita sullo schermo, TIENI PREMUTO un terzo per parare l'attacco con lo scudo.",
        "Tenendo un dito sullo schermo, fai scorrere seccamente un altro dito %s." } },
    { "Spanish", { "hacia la IZQUIERDA del héroe", "hacia la DERECHA del héroe",
                 "hacia donde MIRA el héroe", "hacia la ESPALDA del héroe" },
      { "Mientras mantienes pulsado R1, pulsa UNA VEZ X para 'Atacar'. El héroe girará hacia el enemigo más cercano.",
        "Mientras mantienes pulsado R1, pulsa UNA VEZ B, y el héroe 'Esquivará' el ataque.",
        "Mientras mantienes pulsado R1, pulsa y MANTÉN L1 para protegerte del ataque entrante.",
        "Mientras mantienes pulsado R1, mueve con un golpe seco uno de los sticks %s." },
      { "Mientras mantienes pulsada la tecla MAYÚS, pulsa UNA VEZ X para 'Atacar' al enemigo más cercano.",
        "Mientras mantienes pulsada la tecla MAYÚS, pulsa UNA VEZ ESC, y el héroe 'Esquivará' el ataque.",
        "Mientras mantienes pulsada la tecla MAYÚS, pulsa y MANTÉN AV PÁG para protegerte del ataque entrante.",
        "Mientras mantienes pulsada la tecla MAYÚS, pulsa la flecha que apunta %s." },
      { "Mientras mantienes un dedo en la pantalla, toca UNA VEZ con otro hacia donde te gustaría 'Atacar'.",
        "Mientras mantienes DOS dedos en la pantalla, toca UNA VEZ con un tercero, y el héroe 'Esquivará' el ataque.",
        "Mientras mantienes DOS dedos en la pantalla, apoya y MANTÉN un tercero para protegerte del ataque entrante.",
        "Mientras mantienes un dedo en la pantalla, desliza otro rápidamente %s." } },
    { "Portuguese (PT)", { "para a ESQUERDA do herói", "para a DIREITA do herói", "para onde o herói está VIRADO",
                         "para TRÁS do herói" },
      { "Com o R1 premido, prime UMA VEZ o X para 'Atacar'. O herói vira-se para o inimigo mais próximo.",
        "Com o R1 premido, prime UMA VEZ o B e o herói vai 'Esquivar-se' ao ataque.",
        "Com o R1 premido, prime e MANTÉM premido o L1 para te protegeres do ataque.",
        "Com o R1 premido, move rapidamente um dos manípulos %s." },
      { "Com a tecla SHIFT premida, prime UMA VEZ o X para 'Atacar'. O herói vira-se para o inimigo mais próximo.",
        "Com a tecla SHIFT premida, prime UMA VEZ o ESC e o herói vai 'Esquivar-se' ao ataque.",
        "Com a tecla SHIFT premida, prime e MANTÉM premida a tecla PAGE DOWN para te protegeres do ataque.",
        "Com a tecla SHIFT premida, prime a seta que aponta %s." },
      { "Com um dedo no ecrã, toca UMA VEZ com outro na direção que queres 'Atacar'.",
        "Com DOIS dedos no ecrã, toca UMA VEZ com um terceiro e o herói vai 'Esquivar-se' ao ataque.",
        "Com DOIS dedos no ecrã, pousa e MANTÉM um terceiro para te protegeres do ataque.",
        "Com um dedo no ecrã, desliza outro rapidamente %s." } },
    { "Portuguese", { "para a ESQUERDA do herói", "para a DIREITA do herói", "para onde o herói está VIRADO",
                         "para TRÁS do herói" },
      { "Enquanto segura R1, aperte X UMA VEZ para 'Atacar'. O herói vira-se para o inimigo mais próximo.",
        "Enquanto segura R1, aperte B UMA VEZ e o herói vai 'Esquivar' o ataque.",
        "Enquanto segura R1, aperte e SEGURE L1 para proteger-se do ataque.",
        "Enquanto segura R1, mova rapidamente um dos direcionais %s." },
      { "Enquanto segura a tecla SHIFT, aperte X UMA VEZ para 'Atacar'. O herói vira-se para o inimigo mais próximo.",
        "Enquanto segura a tecla SHIFT, aperte ESC UMA VEZ e o herói vai 'Esquivar' o ataque.",
        "Enquanto segura a tecla SHIFT, aperte e SEGURE PAGE DOWN para proteger-se do ataque.",
        "Enquanto segura a tecla SHIFT, aperte a seta que aponta %s." },
      { "Enquanto mantém um dedo na tela, toque UMA VEZ com outro na direção em que deseja 'Atacar'.",
        "Enquanto mantém DOIS dedos na tela, toque UMA VEZ com um terceiro e o herói vai 'Esquivar' o ataque.",
        "Enquanto mantém DOIS dedos na tela, encoste e SEGURE um terceiro para proteger-se do ataque.",
        "Enquanto mantém um dedo na tela, deslize outro rapidamente %s." } },
    { "Russian", { "ВЛЕВО от героя", "ВПРАВО от героя", "ВПЕРЕД, куда смотрит герой", "НАЗАД, за спину героя" },
      { "Удерживая R1, нажми X ОДИН раз, чтобы АТАКОВАТЬ. Герой повернется к ближайшему врагу.",
        "Удерживая R1, нажми B ОДИН раз, и герой увернется от атаки.",
        "Удерживая R1, нажми и УДЕРЖИВАЙ L1, чтобы закрыться щитом от атаки.",
        "Удерживая R1, резко отклони любой стик %s." },
      { "Удерживая SHIFT, нажми X ОДИН раз, чтобы АТАКОВАТЬ. Герой повернется к ближайшему врагу.",
        "Удерживая SHIFT, нажми ESC ОДИН раз, и герой увернется от атаки.",
        "Удерживая SHIFT, нажми и УДЕРЖИВАЙ PAGE DOWN, чтобы закрыться щитом от атаки.",
        "Удерживая SHIFT, нажми стрелку %s." },
      { "Удерживая один палец на экране, коснись ОДИН раз другим там, где хочешь АТАКОВАТЬ.",
        "Удерживая ДВА пальца на экране, коснись ОДИН раз третьим, и герой увернется от атаки.",
        "Удерживая ДВА пальца на экране, прижми и УДЕРЖИВАЙ третий, чтобы закрыться щитом от атаки.",
        "Удерживая один палец на экране, резко проведи другим %s." } },
    { "Dutch", { "naar LINKS van de held", "naar RECHTS van de held", "in de KIJKRICHTING van de held", "ACHTER de held" },
      { "Hou R1 ingedrukt en druk éénmaal op X om aan te vallen. De held draait zich naar de dichtste vijand.",
        "Hou R1 ingedrukt en druk éénmaal op B, en de held zal de aanval ontwijken.",
        "Hou R1 ingedrukt en hou ook L1 ingedrukt om de aanval met je schild af te weren.",
        "Hou R1 ingedrukt en duw één van de sticks met een ruk %s." },
      { "Hou de SHIFT-toets ingedrukt en druk éénmaal op X om aan te vallen. De held draait zich naar de dichtste vijand.",
        "Hou de SHIFT-toets ingedrukt en druk éénmaal op ESC, en de held zal de aanval ontwijken.",
        "Hou de SHIFT-toets ingedrukt en hou ook PAGE DOWN ingedrukt om de aanval met je schild af te weren.",
        "Hou de SHIFT-toets ingedrukt en druk op de pijltoets %s." },
      { "Hou één vinger op het scherm en tik éénmaal met een andere in de richting van je aanval.",
        "Hou TWEE vingers op het scherm en tik éénmaal met een derde, en de held zal de aanval ontwijken.",
        "Hou DRIE vingers op het scherm om de aanval met je schild af te weren.",
        "Hou één vinger op het scherm en veeg met een andere snel %s." } }
};
#define LANGUAGE_COUNT ((int)(sizeof(LANGUAGES) / sizeof(LANGUAGES[0])))

/* The game's fonts have a glyph a byte: Latin 1, or for Russian code
 * page 1251 with its last letter at 'v' (as the Russian texts). */
#define UTF8_LEAD 0xC0u
#define CYRILLIC_FIRST 0x410u           /* A .. ya */
#define CYRILLIC_LAST 0x44Fu
#define CP1251_FIRST 0xC0u
#define RUSSIAN_YA 'v'

static void to_font(const char *from, char *out, size_t size)
{
    size_t n = 0;

    while (*from != 0 && n + 1 < size) {
        u32 c = (u8)*from++;

        if (c >= UTF8_LEAD && *from != 0) {
            c = (c & 0x1Fu) << 6 | ((u8)*from++ & 0x3Fu);   /* two bytes: all these texts need */
        }
        if (c == CYRILLIC_LAST) {
            c = RUSSIAN_YA;
        } else if (c >= CYRILLIC_FIRST && c < CYRILLIC_LAST) {
            c = c - CYRILLIC_FIRST + CP1251_FIRST;
        }
        out[n++] = (char)(c < 0x100u ? c : '?');
    }
    out[n] = 0;
}

static const char *move_text(const struct language *l, enum move move, enum input_device device)
{
    static char text[TEXT_MAX];
    char whole[TEXT_MAX];
    const struct moves *m = device == INPUT_DEVICE_PAD ? &l->pad : device == INPUT_DEVICE_TOUCH ? &l->touch : &l->keys;

    switch (move) {
    case MOVE_ATTACK: to_font(m->attack, text, sizeof(text)); break;
    case MOVE_DODGE: to_font(m->dodge, text, sizeof(text)); break;
    case MOVE_SHIELD: to_font(m->shield, text, sizeof(text)); break;
    default:
        snprintf(whole, sizeof(whole), m->sweep, l->direction[move - MOVE_LEFT]);
        to_font(whole, text, sizeof(text));
        break;
    }
    return text;
}

/* The game's own line, Shift for its Ctrl. */
static const char *with_shift(const char *text)
{
    static const char *const CTRL[] = { "CTRL", "STRG", "CTR" };    /* the Spanish line's slip */
    static char out[TEXT_MAX];
    size_t i;

    for (i = 0; i < sizeof(CTRL) / sizeof(CTRL[0]); i++) {
        const char *at = strstr(text, CTRL[i]);

        if (at != NULL) {
            snprintf(out, sizeof(out), "%.*sSHIFT%s", (int)(at - text), text, at + strlen(CTRL[i]));
            return out;
        }
    }
    return text;
}

const char *controltext(const char *key, const char *text, enum input_device device)
{
    const char *name = platform_language_name(platform_language());
    int i, l;

    for (i = 0; i < LINE_COUNT && strcmp(LINES[i].key, key) != 0; i++) {
    }
    if (i == LINE_COUNT) {
        return text;
    }
    if (device == INPUT_DEVICE_MOUSE) {
        return platform_ctrl_is_taken() ? with_shift(text) : text;
    }
    for (l = 0; l < LANGUAGE_COUNT && !slv_same_name(LANGUAGES[l].name, name); l++) {
    }
    /* A language not here keeps the game's own text. */
    return l < LANGUAGE_COUNT ? move_text(&LANGUAGES[l], LINES[i].move, device) : text;
}

int controltext_check(void)
{
    static const enum input_device DEVICES[] = { INPUT_DEVICE_PAD, INPUT_DEVICE_KEYBOARD, INPUT_DEVICE_TOUCH };
    int l, d, m, bad = 0;

    for (l = 0; l < LANGUAGE_COUNT; l++) {
        for (d = 0; d < 3; d++) {
            for (m = MOVE_ATTACK; m <= MOVE_DOWN; m++) {
                const char *text = move_text(&LANGUAGES[l], (enum move)m, DEVICES[d]);

                /* The box keeps a lesson's last page: it has to be the only one. */
                int fits = *textbox_page_end(text) == 0;

                bad += !fits;
                printf("%s %d %d%s: %s\n", LANGUAGES[l].name, d, m, fits ? "" : " TOO LONG", text);
            }
        }
    }
    printf("%d control texts too long\n", bad);
    return bad != 0;
}
