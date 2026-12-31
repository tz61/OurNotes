#pragma once

#include <map>
#include <string>
#include <vector>

#include "core/json.h"

// Item type / field / creator-type schema, generated from Zotero (tools/gen_schema.py)
// and compiled into the binary.
namespace on::schema {

struct Color {
    const char* name;
    const char* hex;
};
extern const std::vector<Color> kAnnotationColors;

// How thick the lines are that mark something on a page: of a drawing, of an area, under words. Kept in
// annotationPosition's "width": of a drawing in points, as in Zotero; the others are thinner or thicker in
// the same proportion, and the usual width is not written there.
struct LineWidth {
    const char* name;   // for people
    const char* value;  // in the settings and on the command line
    double width;
};
extern const std::vector<LineWidth> kLineWidths;  // thin, medium, thick
constexpr double kUsualLineWidth = 2;

bool hasLine(const Json& annotation);  // a drawing, an area (not a picture) or an underline
double lineWidthOf(const Json& annotation);
void setLineWidth(Json* annotation, double width);  // of one that has a line, with its position there
double lineWidthNamed(const std::string& value);  // 0: there is none of that name
const LineWidth& lineWidthNearest(double width);

extern const char* const kLinkModes[];  // imported_file, imported_url, linked_file, linked_url, embedded_image

bool isRegularType(const std::string& itemType);
bool isStoredLinkMode(const std::string& linkMode);  // file lives in storage/<key>/

std::vector<std::string> itemTypes(bool regularOnly = true);  // sorted by label
bool isValidType(const std::string& itemType);
std::vector<std::string> fieldsFor(const std::string& itemType);
bool hasField(const std::string& itemType, const std::string& field);
std::map<std::string, std::string> baseFieldMap(const std::string& itemType);  // specific -> base
std::string getField(const Json& data, const std::string& baseField);           // honours mapped fields
std::vector<std::string> creatorTypesFor(const std::string& itemType);
std::string primaryCreatorType(const std::string& itemType);

std::string typeLabel(const std::string& itemType);
std::string fieldLabel(const std::string& field);
std::string creatorLabel(const std::string& creatorType);

const Json& cslMappings();  // {"types":{csl:[zotero...]}, "fields":{...}, "names":{...}}

// Convert item data to another type, mapping base fields; returns fields that were dropped.
Json convertType(const Json& data, const std::string& newType, Json* dropped = nullptr);

} // namespace on::schema
