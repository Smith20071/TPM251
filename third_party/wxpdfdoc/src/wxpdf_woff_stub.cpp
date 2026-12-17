// В проект встроен только TTF-путь wxPdfDocument: WOFF/WOFF2 не используем,
// чтобы не тащить woff2/brotli. Эти заглушки закрывают символы, на которые
// ссылаются pdffontdatatruetype.cpp / pdffontdataopentype.cpp.
#include <wx/mstream.h>
#include "woff/woffconverter.h"
#include "woff/woff2converter.h"

bool WoffConverter::IsWoffFont(wxInputStream*) { return false; }
wxMemoryInputStream* WoffConverter::Convert(wxInputStream*) { return nullptr; }
bool Woff2Converter::IsWoff2Font(wxInputStream*) { return false; }
wxMemoryInputStream* Woff2Converter::Convert(wxInputStream*) { return nullptr; }
