#pragma once

#include <wx/string.h>

struct SerialFailure;

wxString FormatSerialFailure(const SerialFailure& failure);
