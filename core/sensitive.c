#include "privacy.h"
#include "field_variants.h"
#include "calling_codes.h"

static int digit(char c) { return c >= '0' && c <= '9'; }
static int alpha(char c) { return c >= 'a' && c <= 'z'; }
static int hex(char c) { return digit(c) || (c >= 'a' && c <= 'f'); }

static int field(const char *key, int mode)
{
    // Character folding occurs in alphabet.h. Spaces and punctuation are skipped.
    if (mode & SV_PHONE) {
        const char *titles[] = {"tel", "mob", "phone", "mobile"};
        for (unsigned i = 0; i < sizeof(titles) / sizeof(*titles); i++) {
            const char *a = key, *b = titles[i];
            while (*b && *a == *b) { ++a; ++b; }
            if (!*a && !*b) return SV_LABEL | SV_HIDE;
        }
    }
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
        {SV_PHONE, "phonenumber"}, {SV_PHONE, "telephone"}, {SV_PHONE, "nomertelefona"},
        {SV_PHONE, "kontaktnyinomer"}, {SV_PHONE, "nomermobilnogo"}, {SV_PHONE, "telefon"},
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

static int contains(const char *s, const char *part)
{
    for (; *s; s++) {
        int k = 0;
        while (part[k] && s[k] == part[k]) k++;
        if (!part[k]) return 1;
    }
    return 0;
}

// A port next to an address can lose its colon or a dot in small fonts.
// Require extra structure before accepting an incomplete four-octet match.
static int endpoint(const char *s, int n)
{
    for (int i = 0; i < n; i++) {
        if (!digit(s[i]) || (i && (digit(s[i-1]) || s[i-1] == '+'))) continue;
        int lengths[4] = {0}, ports = 0, dots = 0, j = i;
        while (j < n && digit(s[j])) {
            while (j < n && digit(s[j])) { ++lengths[dots]; j++; }
            if (dots == 3 || j+1 >= n || !digit(s[j+1]) || (s[j] != '.' && s[j] != ',')) break;
            ++j;
            ++dots;
        }
        if (j < n && s[j] == ':') {
            j++;
            while (j < n && digit(s[j])) { ports++; j++; }
        }
        int path = j < n && s[j] == '/';
        int count = lengths[0]+lengths[1]+lengths[2]+lengths[3];
        if (lengths[0] > 4 || !dots || count < 4) continue;
        if (dots == 3 && lengths[1] <= 3 && lengths[2] <= 3 &&
            (lengths[3] >= 4 && lengths[3] <= 8)) return 1;
        if (dots >= 2 && ports >= 3 && ports <= 5 && count >= 5 && count <= 13 &&
            (dots == 3 || path || lengths[2] > 2 || lengths[0] == 3)) return 1;
        if (!ports && dots == 2 && lengths[0] <= 3 && lengths[1] <= 3 && lengths[2] >= 5 &&
            lengths[2] <= 9 && count >= 9) return 1;
        if (path && dots >= 1 && count >= 7 && (ports || lengths[dots] >= 5)) return 1;
    }
    return 0;
}

static int address(const char *s, int n)
{
    for (int i = 0; i < n; ++i) {
        if (!digit(s[i]) || (i && (digit(s[i-1]) || s[i-1] == '+' || s[i-1] == '.'))) continue;
        int j = i, octets = 0;
        while (j < n && digit(s[j])) {
            int value = 0, start = j;
            while (j < n && j - start < 4 && digit(s[j])) value = value * 10 + (s[j++] - '0');
            if (j - start > 3 || value > 255) break;
            if (++octets == 4) {
                if (j + 1 >= n || s[j] != '.' || !digit(s[j+1])) return 1;
                break;
            }
            if (j == n || (s[j] != '.' && s[j] != ',')) break;
            j++;
            if (j + 1 < n && s[j] == '-' && digit(s[j+1])) j++;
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
    return endpoint(s, n);
}

static int country_length(const char *s, int n, int digits, int partial)
{
    int code = 0, used = 0;
    for (int j = 0; j < n && used < 3; j++) {
        if (!digit(s[j])) continue;
        code = code * 10 + (s[j] - '0');
        ++used;
        int length = digits - used;
        if (code > 0 && sv_lengths[code] && length >= 0 && length <= 20) {
            unsigned bits = sv_lengths[code] >> length;
            if (partial ? bits != 0 : bits & 1u) return 1;
        }
    }
    return 0;
}

// The browser often puts a magnifier and an action label on the same line.
// Keep counters in usernames and numbers embedded in ordinary prose visible.
static int action(const char *key)
{
    return contains(key,"andeks") || contains(key,"alisu") || contains(key,"sprosi") ||
           contains(key,"naiti") || contains(key,"search") || contains(key,"google");
}

static int host(const char *s, int n, const char *name)
{
    for (int i = 0; i < n; i++) {
        if (i && (alpha(s[i-1]) || digit(s[i-1]) || s[i-1] == '-' || s[i-1] == '@')) continue;
        int j = 0;
        while (i+j < n && name[j] && s[i+j] == name[j]) ++j;
        if (!name[j] && (i+j == n || (!alpha(s[i+j]) && !digit(s[i+j]) &&
                                      s[i+j] != '.' && s[i+j] != '-'))) return 1;
    }
    return 0;
}

int sv_cue(const char *s, int n, int mode)
{
    if (n < 2 || n > SV_STEPS) return 0;
    char key[SV_STEPS+1], lower[SV_STEPS];
    int k = 0, digits = 0, letters = 0, bits = 0;
    for (int i = 0; i < n; i++) {
        char ch = s[i];
        if (ch >= 'A' && ch <= 'Z') ch += 'a'-'A';
        lower[i] = ch;
        letters += alpha(ch);
        digits += digit(ch);
        if (alpha(ch) || digit(ch) || ch == '.') key[k++] = ch;
    }
    key[k] = 0;
    if ((mode & SV_NUMBERS) && (digits == 4 || digits == 8 || digits == 12) && letters <= 1) {
        int run = 0, valid = 1;
        for (int j = 0; j < n; ++j) {
            if (digit(s[j])) ++run;
            else if (s[j] == ' ' || s[j] == '-') {
                if (run % 4) valid = 0;
            } else if (!alpha(lower[j]) || (j && j != n-1)) valid = 0;
        }
        if (valid) bits |= digits >= 8 ? SV_QUARTETS : SV_QUARTET;
    }
    if (mode & SV_SITES) {
        if (contains(key,"porn") || contains(key,"hentai")) bits |= SV_SITE_WORD;
        if (contains(key,"pornhub") || contains(key,"hanime") || contains(key,"xvideos") ||
            contains(key,"xhamster")) bits |= SV_SITE_BRAND;
        if (host(lower,n,"pornhub.com") || host(lower,n,"pornhub.org") || host(lower,n,"xvideos.com") ||
            host(lower,n,"xhamster.com") || host(lower,n,"hanime.tv") || host(lower,n,"x.ahen.me"))
            bits |= SV_SITE_HOST;
    }
    if ((mode & SV_GAMBLING) &&
        (host(lower,n,"stake.com") || host(lower,n,"rollbit.com") || host(lower,n,"duelbits.com") ||
         host(lower,n,"roobet.com") || host(lower,n,"blaze.com") || host(lower,n,"gamdom.com")))
        bits |= SV_SITE_HOST;
    if (mode & SV_PHONE) {
        if (action(key)) bits |= SV_QUERY;
        if (digits >= 6 && digits <= 11 && letters <= 1) bits |= SV_DIGITS;
        if (digits >= 2 && digits <= 4 && digits == n) bits |= SV_DIAL_TAIL;
        if (!letters && digits >= 6 && digits <= 13 && (s[0] == '+' || s[0] == '(' ||
            ((s[0] == '7' || s[0] == '8') && (s[1] == ' ' || s[1] == '(' || s[1] == '-')))) {
            int valid = 1;
            for (int j = 1; j < n; ++j)
                valid &= digit(s[j]) || s[j] == ' ' || s[j] == '-' || s[j] == '(' || s[j] == ')';
            if (valid) bits |= SV_DIAL_HEAD;
        }
    }
    if (mode & SV_IP) {
        int j = n, dots = 0, tail = 0, colon = 0;
        while (j > 0) {
            char ch = s[--j];
            if (ch == '.' || ch == ',') dots++;
            else if (ch == ':') colon++;
            else if (digit(ch)) tail++;
            else break;
        }
        if (tail >= 4 && tail <= 15 && dots && dots <= 3 && colon <= 1) bits |= SV_IP_HEAD;
        int run = 0;
        dots = colon = 0;
        for (j = 0; j < n; j++) {
            if (s[j] == '.' || s[j] == ',') ++dots;
            else if (s[j] == ':') ++colon;
            else if (digit(s[j])) ++run;
            else break;
        }
        if (run >= 3 && run <= 12 && (colon || dots) &&
            ((j < n && s[j] == '/') || (colon && dots && run >= 5))) bits |= SV_IP_TAIL;
    }
    return bits;
}

static int suggestion(const char *s, int n, const char *key)
{
    int search = action(key);
    for (int i = 0; i < n; i++) {
        if (!digit(s[i]) || (i && (digit(s[i-1]) || alpha(s[i-1]) || s[i-1] == ':'))) continue;
        int j = i;
        while (j < n && digit(s[j])) ++j;
        int count = j-i;
        if (count >= 6 && count <= 11 && (j == n || s[j] == ' ' || s[j] == '-')) {
            if (search) return 1;
            int space = j;
            while (j < n && s[j] == ' ') ++j;
            if (i == 0 && j < n && j-space >= 2 && alpha(s[j])) return 1;
        }
    }
    if (search) {
        int digits = 0;
        for (int i = 0; i < n && i < 13; i++) digits += digit(s[i]);
        if (digits >= 5) return 1;
    }
    return 0;
}

// Inspect complete runs before assigning a category. A card can have a
// ten-digit prefix, and four dotted octets belong to the network switch.
static int numbers(const char *s, int n, int mode)
{
    for (int i = 0; i < n;) {
        int start = i, plus = s[i] == '+';
        if (!plus && !digit(s[i])) { ++i; continue; }
        int attached = !plus && i && (alpha(s[i-1]) || (s[i-1] >= 'A' && s[i-1] <= 'Z'));
        i += plus;
        int first = -1, digits = 0, groups = 0, size[4] = {0};
        int dots = 0, separated = 1;
        while (i < n) {
            char c = s[i];
            if (digit(c)) {
                if (first < 0) first = i;
                digits++;
                if (separated) groups++;
                if (groups <= 4) size[groups-1]++;
                separated = 0;
            } else if (c == ' ' || c == '-' || c == '(' || c == ')' || c == '.' ||
                       (plus && c == '/' && digits < 7 && !separated && i + 1 < n && digit(s[i+1]))) {
                if (c == '.' && i + 1 < n && digit(s[i+1])) dots++;
                separated = 1;
            } else break;
            ++i;
        }
        if (plus && digits && digits < 6 && (mode & SV_PHONE) && i == n &&
            country_length(s+first, i-first, digits, 1)) return SV_HIDE;
        if (attached || digits < 6 || (!plus && dots == 3 && groups == 4)) continue;
        // A short local number has no dialling prefix. Require a standalone
        // value so that counters embedded in chat and usernames stay readable.
        if (!plus && digits < 10) {
            int whole = 1;
            for (int j = 0; j < start; ++j) whole &= s[j] == ' ' || s[j] == '(';
            for (int j = i; j < n; ++j) whole &= s[j] == ' ' || s[j] == ')';
            if (!whole) continue;
        }
        if (!plus && dots && (groups < 3 || size[0] > 4 || size[1] > 4 || size[2] > 4)) continue;
        // The space before a clock can disappear in small date stamps.
        if (!plus && i < n && s[i] == ':' && digits <= 10 && size[1] == 2) {
            int date = (size[0] == 4 && size[2] == 2) || (size[0] == 2 && size[2] == 4);
            if ((groups == 4 && date) || (groups == 3 && digits >= 9 &&
                (size[0] == 4 || size[0] == 2))) continue;
        }
        int international = plus;
        if (digits >= 10 && s[first] == '0' && s[first+1] == '0') {
            int next = first+2;
            while (next < i && !digit(s[next])) ++next;
            international |= next < i && s[next] != '0';
        }
        int local = (groups == 1 && digits >= 6 && digits <= 9) ||
                    (groups == 2 && size[0] >= 2 && size[0] <= 4 && size[1] >= 3 && size[1] <= 5) ||
                    (groups == 3 && size[0] == 2 && size[1] == 2 && (size[2] == 2 || size[2] == 3)) ||
                    (groups == 3 && size[0] == 3 &&
                     ((size[1] == 2 && size[2] == 2) || (size[1] == 3 && size[2] == 3))) ||
                    (groups == 2 && (size[0] == 3 || size[0] == 4) && size[1] == 4);
        int known = digits >= 12 && digits <= 15 && s[first] != '0' && groups <= 3 &&
                    country_length(s+first,i-first,digits,0);
        if (international || local || known || digits == 10 || digits == 11) {
            if (mode & SV_PHONE) return SV_HIDE;
            if (international) continue;
        }
        if ((digits >= 12 || (digits == 9 && !local)) && !plus && (mode & SV_NUMBERS)) return SV_HIDE;
    }
    return 0;
}

// At small sizes a dash may decode as punctuation and the optional trunk
// digit in parentheses as a letter. Only repair standalone dial strings.
static int small_phone(const char *s, int n)
{
    char copy[SV_STEPS];
    int digits = 0, fixes = 0, dash = 0, bracket = 0, closed = 0;
    for (int i = 0; i < n; i++) {
        char ch = s[i];
        if (digit(ch)) ++digits;
        else if (ch == '(') ++bracket;
        else if (ch == ')') ++closed;
        else if (ch == '-') ++dash;
        else if (i && i+1 < n && (ch == '=' || ch == '!' || ch == '?') &&
                 digits >= 8 && dash && digit(s[i-1]) && digit(s[i+1])) {
            ch = '-';
            ++fixes;
        } else if (i && i+1 < n && s[0] == '+' && s[i-1] == '(' && s[i+1] == ')' &&
                   (ch == '?' || ch == 'o' || ch == 'O')) {
            ch = '0';
            ++fixes;
        } else if (ch != ' ' && (ch != '+' || i)) return 0;
        copy[i] = ch;
    }
    if (digits < 7 || digits > 15 || fixes > 1) return 0;
    if (fixes && numbers(copy, n, SV_PHONE)) return 1;
    return s[0] == '(' && bracket == 1 && !closed && dash == 1 && digits >= 8 && digits <= 10;
}

int sv_sensitive(const char *s, int length, int mode)
{
    if (length <= 0 || !mode) return 0;
    if (length > SV_STEPS || (mode & SV_ALL_TEXT)) return SV_HIDE;
    char key[SV_STEPS + 1], compact[SV_STEPS + 1];
    unsigned char space[SV_STEPS];
    int letters = 0, n = 0, stars = 0;
    int big = 0, big_digits = 0, big_alpha = 0, digit_runs = 0, opaque = 0;
    for (int i = 0; i < length; ++i) {
        char c = s[i];
        if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
        if (alpha(c) || digit(c)) key[letters++] = c;
        if (c != ' ') {
            space[n] = i > 0 && s[i-1] == ' ';
            compact[n++] = c;
        }
        stars = c == '*' ? stars + 1 : 0;
        if (stars >= 3 && (mode & SV_PASSWORD)) return SV_HIDE;
        if (alpha(c) || digit(c) || c == '_' || c == '-') {
            big++;
            big_digits += digit(c);
            big_alpha += alpha(c);
            if (digit(c) && (!i || !digit(s[i-1]))) digit_runs++;
            // A word with one year in the middle is common in usernames.
            if (big >= 24 && big_alpha >= 9 && big_digits >= 4 &&
                (digit_runs > 1 || big_digits > 4 || big >= 30 || big > big_alpha + big_digits)) opaque = 1;
        } else big = big_digits = big_alpha = digit_runs = 0;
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
    if ((mode & SV_PHONE) && suggestion(s, length, key)) return SV_HIDE;
    if ((mode & (SV_PHONE | SV_NUMBERS)) && numbers(s, length, mode)) return SV_HIDE;
    if ((mode & SV_PHONE) && small_phone(s, length)) return SV_HIDE;
    if (opaque && (mode & SV_KEYS)) return SV_HIDE;
    return 0;
}
