// SPDX-FileCopyrightText: 2026 Cutefish Spotlight Contributors
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <string>
#include <libintl.h>
#include <locale.h>

namespace spotlight {

// Traductor basado en GNU gettext.
// Soporta: inglés (en_US), francés (fr_FR), español (es_ES).
// Instala los archivos .mo en $prefix/share/locale/<lang>/LC_MESSAGES/
class Translator
{
public:
    static void init(const std::string& localeDir)
    {
        setlocale(LC_ALL, "");
        // Keep numeric parsing in the C locale: the SVG rasteriser reads the
        // numbers of the icon files with the C locale's rules. Under a locale
        // with a comma decimal separator (es_ES, de_DE...) every SVG fails to
        // parse and the icons come out blank, while PNG ones still draw.
        setlocale(LC_NUMERIC, "C");
        bindtextdomain("spotlight", localeDir.c_str());
        textdomain("spotlight");
    }

    static std::string tr(const std::string& msgid)
    {
        return gettext(msgid.c_str());
    }

    static std::string tr(const std::string& msgid, const std::string& msgidPlural, unsigned long n)
    {
        return ngettext(msgid.c_str(), msgidPlural.c_str(), n);
    }

    static std::string localeName()
    {
        const char* lang = std::getenv("LC_MESSAGES");
        if (!lang || !*lang)
            lang = std::getenv("LANG");
        if (!lang)
            return "C";
        return lang;
    }
};

#define TR(msgid) spotlight::Translator::tr(msgid)
#define TRN(msgid, msgid_plural, n) spotlight::Translator::tr(msgid, msgid_plural, n)

} // namespace spotlight
