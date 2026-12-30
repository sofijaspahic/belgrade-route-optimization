// yaml.hpp — a small YAML subset reader for experiment configs.
//
// Supported: nested maps by indentation (2 spaces), scalars, inline lists
// "[a, b, c]", inline maps "{a: 1, b: [2, 3]}", block lists of maps
// ("- key: value"), and "#" comments.
// That is all the configs in configs/ use; anything fancier is rejected.
#pragma once

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace cm {

class YamlNode {
public:
    enum Kind { Null, Scalar, Map, Seq };

    static YamlNode load_file(const std::string& path);
    static YamlNode parse(const std::string& text);

    Kind kind() const { return kind_; }
    bool has(const std::string& key) const;
    const YamlNode& operator[](const std::string& key) const;   // Null node if missing
    const YamlNode& operator[](size_t i) const;
    size_t size() const;
    const std::vector<std::string>& keys() const { return order_; }

    // Typed access with defaults: cfg["agents"]["radius"].num(0.25)
    double num(double def) const;
    int integer(int def) const;
    bool boolean(bool def) const;
    std::string str(const std::string& def) const;
    std::vector<double> nums() const;
    std::vector<std::string> strs() const;

    // Path access: cfg.at("sim.dt").num(0.25)
    const YamlNode& at(const std::string& dotted) const;

private:
    Kind kind_ = Null;
    std::string scalar_;
    std::map<std::string, YamlNode> map_;
    std::vector<std::string> order_;
    std::vector<YamlNode> seq_;
    friend struct YamlParser;
};

}  // namespace cm
