// Terjemahan teks bagian GAS NGEDIT: semua teks berbahasa Inggris dengan konteks "Gas",
// terjemahan Indonesia ada di translations/shotcut_id.ts.
#ifndef GASTR_H
#define GASTR_H

#include <QCoreApplication>
#include <QString>

inline QString T(const char *source)
{
    return QCoreApplication::translate("Gas", source);
}

#endif // GASTR_H
