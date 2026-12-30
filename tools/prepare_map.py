"""Convert an Overpass `out geom` JSON response to GeoJSON.

Uses only Python's standard library. The checked-in map is already converted;
this tool exists so the data preparation is reproducible.
"""

import argparse
import json
from pathlib import Path


def convert_element(element):
    properties = {"@id": f"{element['type']}/{element['id']}"}
    properties.update(element.get("tags", {}))

    if element["type"] == "node" and "lat" in element and "lon" in element:
        geometry = {
            "type": "Point",
            "coordinates": [element["lon"], element["lat"]],
        }
    elif element["type"] == "way" and element.get("geometry"):
        coordinates = [[point["lon"], point["lat"]] for point in element["geometry"]]
        is_closed = len(coordinates) > 3 and coordinates[0] == coordinates[-1]
        is_area = is_closed and ("building" in properties or properties.get("area") == "yes")
        geometry = {
            "type": "Polygon" if is_area else "LineString",
            "coordinates": [coordinates] if is_area else coordinates,
        }
    else:
        return None

    return {
        "type": "Feature",
        "id": properties["@id"],
        "properties": properties,
        "geometry": geometry,
    }


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("input", type=Path, help="Overpass JSON (`out geom`) input")
    parser.add_argument("output", type=Path, help="GeoJSON output")
    args = parser.parse_args()

    document = json.loads(args.input.read_text(encoding="utf-8"))
    features = [convert_element(element) for element in document.get("elements", [])]
    collection = {
        "type": "FeatureCollection",
        "name": "Palata nauke - Kralja Milana x Kneza Milosa",
        "generator": "Smart Belgrade OSM importer",
        "copyright": "© OpenStreetMap contributors, ODbL",
        "features": [feature for feature in features if feature is not None],
    }
    args.output.write_text(
        json.dumps(collection, ensure_ascii=False, indent=2), encoding="utf-8"
    )
    print(f"Saved {args.output} ({len(collection['features'])} features)")


if __name__ == "__main__":
    main()
