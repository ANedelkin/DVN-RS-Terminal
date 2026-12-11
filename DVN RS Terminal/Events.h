#pragma once

#include <wx/event.h>

wxDECLARE_EVENT(EVT_SERIAL_DATA, wxThreadEvent);
wxDECLARE_EVENT(EVT_SERIAL_ERROR, wxThreadEvent);
wxDECLARE_EVENT(EVT_SERIAL_WRITE_COMPLETE, wxThreadEvent);
