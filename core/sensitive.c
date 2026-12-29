#include "privacy.h"
#include "field_variants.h"

static int digit(char c) { return c >= '0' && c <= '9'; }
static int alpha(char c) { return c >= 'a' && c <= 'z'; }
static int hex(char c) { return digit(c) || (c >= 'a' && c <= 'f'); }

static int field(const char *key, int mode)
{
    // Character folding occurs in alphabet.h. Spaces and punctuation are skipped.
    static const struct { int kind; const char *name; } fields[] = {
        {SV_PASSWORD, "password"}, {SV_PASSWORD, "passwd"}, {SV_PASSWORD, "passcode"},
        {SV_PASSWORD, "passphrase"}, {SV_PASSWORD, "pincode"}, {SV_PASSWORD, "onetimecode"},
        {SV_PASSWORD, "recoverycode"}, {SV_PASSWORD, "backupcode"}, {SV_PASSWORD, "verificationcode"},
        {SV_PASSWORD, "securitycode"}, {SV_PASSWORD, "parol"}, {SV_PASSWORD, "pinkod"},
        {SV_PASSWORD, "sekretnyikod"}, {SV_PASSWORD, "kodpodtver"}, {SV_PASSWORD, "kodbezopasnosti"},
        {SV_PASSWORD, "kodizsms"}, {SV_PASSWORD, "kodvhoda"}, {SV_PASSWORD, "koddlavhoda"},
        {SV_PASSWORD, "kodizpisma"}, {SV_PASSWORD, "2facode"}, {SV_PASSWORD, "vremennyikod"},
        {SV_PASSWORD, "odnorazovyikod"}, {SV_PASSWORD, "rezervnyikod"},
        {SV_PASSWORD, "smscode"}, {SV_PASSWORD, "authenticationcode"}, {SV_PASSWORD, "logincode"},
        {SV_KEYS, "apikey"}, {SV_KEYS, "apisecret"}, {SV_KEYS, "apitoken"},
        {SV_KEYS, "aplkey"}, {SV_KEYS, "apltoken"}, {SV_KEYS, "aplsecret"},
        {SV_KEYS, "privatekey"}, {SV_KEYS, "secretkey"}, {SV_KEYS, "accesstoken"},
        {SV_KEYS, "accestoken"}, {SV_KEYS, "accessoken"},
        {SV_KEYS, "accesskey"}, {SV_KEYS, "authorization"}, {SV_KEYS, "streamkey"},
        {SV_KEYS, "sessionid"}, {SV_KEYS, "walletseed"}, {SV_KEYS, "seedphrase"},
        {SV_KEYS, "kluctranslacii"}, {SV_KEYS, "kluctransl"}, {SV_KEYS, "klucpotoka"},
        {SV_KEYS, "sekretnyikluc"},
        {SV_KEYS, "klucstrima"}, {SV_KEYS, "klucefira"}, {SV_KEYS, "kluctvica"},
        {SV_KEYS, "klucapi"}, {SV_KEYS, "sekretnyitoken"}, {SV_KEYS, "tokenbota"},
        {SV_KEYS, "bottoken"}, {SV_KEYS, "refreshtoken"}, {SV_KEYS, "clientsecret"},
        {SV_KEYS, "tokendostupa"}, {SV_KEYS, "klucvesania"}, {SV_KEYS, "apikluc"},
        {SV_IP, "ipaddress"}, {SV_IP, "yourip"}, {SV_IP, "ipadres"}, {SV_IP, "vasip"},
        {SV_IP, "adresseti"}, {SV_IP, "vnesniiip"}, {SV_IP, "ipservera"},
        {SV_IP, "publicip"}, {SV_IP, "serverip"},
        {SV_EMAIL, "email"}, {SV_EMAIL, "adrespocty"}, {SV_EMAIL, "elektronnaapocta"},
        {SV_EMAIL, "elpocta"}, {SV_EMAIL, "elektronnyiadres"},
        {SV_PHONE, "phonenumber"}, {SV_PHONE, "telephone"}, {SV_PHONE, "telefon"},
        {SV_PHONE, "mobilnyi"}, {SV_PHONE, "mobilephone"},
        {SV_NUMBERS, "cardnumber"}, {SV_NUMBERS, "cvv"}, {SV_NUMBERS, "bankovskaakarta"},
        {SV_NUMBERS, "accountnumber"}, {SV_NUMBERS, "kodskarty"},
        {SV_NUMBERS, "nomerkarty"}, {SV_NUMBERS, "nomersceta"}, {SV_NUMBERS, "iban"},
        {SV_IDENTITY, "homeaddress"}, {SV_IDENTITY, "deliveryaddress"}, {SV_IDENTITY, "fullname"},
        {SV_IDENTITY, "fullnane"}, {SV_IDENTITY, "fullnrame"},
        {SV_IDENTITY, "username"}, {SV_IDENTITY, "dateofbirth"}, {SV_IDENTITY, "passport"},
        {SV_IDENTITY, "login"}, {SV_IDENTITY, "imapolzovatela"}, {SV_IDENTITY, "polnoeima"},
        {SV_IDENTITY, "familia"}, {SV_IDENTITY, "adresprojivania"}, {SV_IDENTITY, "adresdostavki"},
        {SV_IDENTITY, "nomerpasporta"}, {SV_IDENTITY, "nomerdokumenta"}, {SV_IDENTITY, "passportnumber"},
        {SV_IDENTITY, "poctovyiadres"}, {SV_IDENTITY, "adresregistracii"}, {SV_IDENTITY, "mailingaddress"},
        {SV_IDENTITY, "pasport"}, {SV_IDENTITY, "datarojdenia"}, {SV_IDENTITY, "snils"}
    };
    for (unsigned i = 0; i < sizeof(fields) / sizeof(*fields); i++) {
        if (!(fields[i].kind & mode)) continue;
        for (const char *s = key; *s; s++) {
            const char *a = s, *b = fields[i].name;
            while (*b && *a == *b) { ++a; ++b; }
            if (*b) continue;
            if (fields[i].kind == SV_IDENTITY && s != key && *a) continue;
            int suffix = 0;
            while (alpha(a[suffix])) ++suffix;
            int title = !*a || (fields[i].kind == SV_PASSWORD && a - s >= 8 && suffix <= 7 && !a[suffix]);
            return SV_HIDE | (title ? SV_LABEL : 0);
        }
    }
    for (unsigned i = 0; i < sizeof(sv_variants) / sizeof(*sv_variants); i++) {
        if (!(sv_variants[i].kind & mode)) continue;
        const char *a = key, *b = sv_variants[i].name;
        if (sv_variants[i].kind == SV_KEYS) {
            const char *prefix = "primary";
            while (*prefix && *prefix == *a) { ++a; ++prefix; }
            if (*prefix) a = key;
        }
        while (*b && *a == *b) { ++a; ++b; }
        if (!*b) return SV_HIDE | (*a ? 0 : SV_LABEL);
    }
    return 0;
}

static int address(const char *s, int n)
{
    for (int i = 0; i < n; ++i) {
        if (!digit(s[i]) || (i && digit(s[i-1]))) continue;
        int j = i, octets = 0;
        while (j < n && digit(s[j])) {
            int value = 0, start = j;
            while (j < n && j - start < 4 && digit(s[j])) value = value * 10 + (s[j++] - '0');
            if (j - start > 3 || value > 255) break;
            if (++octets == 4) return 1;
            if (j == n || (s[j] != '.' && s[j] != ',')) break;
            j++;
        }
    }
    for (int i = 0; i < n;) {
        if (!hex(s[i]) && s[i] != ':') { ++i; continue; }
        int start = i, colons = 0, pair = 0, letters = 0;
        while (i < n && (hex(s[i]) || s[i] == ':')) {
            if (s[i] == ':') {
                colons++;
                pair |= i > start && s[i-1] == ':';
            } else letters++;
            ++i;
        }
        // A four-part recording timecode also has three colons. IPv6 has
        // more, or a compressed run. OCR can lose one colon inside brackets.
        if ((colons >= 4 && letters >= 4) || (pair && letters > 0)) return 1;
        if (start && s[start-1] == '[' && colons && letters >= 6 &&
            (colons >= 2 || (i < n && (s[i] == ']' || s[i] == '=')))) return 1;
    }
    return 0;
}

int sv_sensitive(const char *s, int length, int mode)
{
    if (length <= 0 || !mode) return 0;
    if (length > SV_STEPS || (mode & SV_ALL_TEXT)) return SV_HIDE;
    char key[SV_STEPS + 1], compact[SV_STEPS + 1];
    unsigned char space[SV_STEPS];
    int letters = 0, n = 0, stars = 0, digits = 0, most = 0, plus = 0, phone = 0;
    int big = 0, big_digits = 0, big_alpha = 0, opaque = 0, attached = 0, number = 0;
    for (int i = 0; i < length; ++i) {
        char c = s[i];
        if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
        if (alpha(c) || digit(c)) key[letters++] = c;
        if (c != ' ') {
            space[n] = i > 0 && s[i-1] == ' ';
            compact[n++] = c;
        }
        if (c == '+') { plus = 1; digits = 0; }
        stars = c == '*' ? stars + 1 : 0;
        if (stars >= 3 && (mode & SV_PASSWORD)) return SV_HIDE;
        if (digit(c)) {
            if (!digits) attached = i > 0 && (alpha(s[i-1]) || (s[i-1] >= 'A' && s[i-1] <= 'Z'));
            ++digits;
            if (digits > most && !attached) most = digits;
            if (plus && digits >= 8) phone = 1;
            if (!attached && !plus && digits >= 12) number = 1;
        } else if (c != ' ' && c != '-' && c != '(' && c != ')' && c != '+') {
            digits = 0;
            plus = 0;
        }
        if (alpha(c) || digit(c) || c == '_' || c == '-') {
            big++;
            big_digits += digit(c);
            big_alpha += alpha(c);
            if (big >= 24 && big_alpha >= 9 && big_digits >= 4) opaque = 1;
        } else big = big_digits = big_alpha = 0;
    }
    key[letters] = compact[n] = 0;
    int label = field(key, mode);
    if (label) return label;
    // Chat mentions and counters should survive. Require a domain suffix.
    for (int i = 1; (mode & SV_EMAIL) && i + 3 < n; i++) {
        if (compact[i] != '@') continue;
        int prev = i - 1;
        if (prev > 0 && compact[prev] == '(') --prev;
        if (!alpha(compact[prev]) && !digit(compact[prev])) continue;
        for (int j = i + 1; j + 1 < n; j++) {
            if (compact[j] == '.' && j >= i + 2 && alpha(compact[j+1])) {
                if (!space[i] || !space[j+1]) return SV_HIDE;
                break;
            }
            if (!alpha(compact[j]) && !digit(compact[j]) && compact[j] != '-') break;
        }
    }
    if ((mode & SV_IP) && address(compact, n)) return SV_HIDE;
    if ((phone || most == 10 || most == 11) && (mode & SV_PHONE)) return SV_HIDE;
    if ((number || (most == 9 && !phone)) && (mode & SV_NUMBERS)) return SV_HIDE;
    if (opaque && (mode & SV_KEYS)) return SV_HIDE;
    return 0;
}
