#include "yaml.hpp"

#include <fstream>
#include <sstream>
#include <stdexcept>

namespace cm {

namespace {
const YamlNode& null_node() {
    static const YamlNode n;
    return n;
}

std::string trim(const std::string& s) {
    auto a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    auto b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

std::string strip_comment(const std::string& s) {
    bool in_quote = false;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '"') in_quote = !in_quote;
        if (s[i] == '#' && !in_quote && (i == 0 || s[i - 1] == ' ' || s[i - 1] == '\t')) return s.substr(0, i);
    }
    return s;
}

std::string unquote(const std::string& s) {
    if (s.size() >= 2 && ((s.front() == '"' && s.back() == '"') || (s.front() == '\'' && s.back() == '\'')))
        return s.substr(1, s.size() - 2);
    return s;
}

struct Line {
    int indent;
    std::string text;
    int number;
};
}  // namespace

// Splits "a, [b, c], {d: e}" at top-level commas (brackets and quotes respected).
static std::vector<std::string> split_top_level(const std::string& text) {
    std::vector<std::string> items;
    std::string current;
    int depth = 0;
    char quote = 0;
    for (char c : text) {
        if (quote) {
            if (c == quote) quote = 0;
        } else if (c == '"' || c == '\'') {
            quote = c;
        } else if (c == '[' || c == '{') {
            ++depth;
        } else if (c == ']' || c == '}') {
            if (--depth < 0) throw std::runtime_error("yaml: unbalanced brackets in '" + text + "'");
        } else if (c == ',' && depth == 0) {
            items.push_back(trim(current));
            current.clear();
            continue;
        }
        current += c;
    }
    if (depth != 0 || quote) throw std::runtime_error("yaml: unbalanced brackets or quotes in '" + text + "'");
    if (!trim(current).empty()) items.push_back(trim(current));
    return items;
}

struct YamlParser {
    std::vector<Line> lines;
    size_t pos = 0;

    static YamlNode scalar(const std::string& v) {
        YamlNode n;
        std::string t = trim(v);
        if (t.size() >= 2 && t.front() == '[' && t.back() == ']') {   // inline list
            n.kind_ = YamlNode::Seq;
            for (const auto& item : split_top_level(t.substr(1, t.size() - 2)))
                if (!item.empty()) n.seq_.push_back(scalar(item));
            return n;
        }
        if (t.size() >= 2 && t.front() == '{' && t.back() == '}') {   // inline map {a: 1, b: 2}
            // Earlier versions silently treated this as one string, so every
            // value inside (speeds, arrival rates, widths) fell back to defaults.
            n.kind_ = YamlNode::Map;
            for (const auto& item : split_top_level(t.substr(1, t.size() - 2))) {
                if (item.empty()) continue;
                const auto colon = item.find(':');
                if (colon == std::string::npos)
                    throw std::runtime_error("yaml: expected 'key: value' inside '" + t + "'");
                const std::string key = unquote(trim(item.substr(0, colon)));
                if (key.empty()) throw std::runtime_error("yaml: empty key inside '" + t + "'");
                if (!n.map_.count(key)) n.order_.push_back(key);
                n.map_[key] = scalar(item.substr(colon + 1));
            }
            return n;
        }
        n.kind_ = YamlNode::Scalar;
        n.scalar_ = unquote(t);
        return n;
    }

    [[noreturn]] void fail(const std::string& msg) const {
        int ln = pos < lines.size() ? lines[pos].number : -1;
        throw std::runtime_error("yaml line " + std::to_string(ln) + ": " + msg);
    }

    // Parses a block (map or sequence) whose lines have exactly `indent` spaces.
    YamlNode block(int indent) {
        YamlNode node;
        if (pos >= lines.size()) return node;
        bool is_seq = lines[pos].text.rfind("- ", 0) == 0 || lines[pos].text == "-";
        node.kind_ = is_seq ? YamlNode::Seq : YamlNode::Map;
        while (pos < lines.size() && lines[pos].indent == indent) {
            std::string t = lines[pos].text;
            if (is_seq) {
                if (t.rfind("-", 0) != 0) fail("expected '- ' in list");
                std::string rest = trim(t.substr(1));
                if (rest.find(':') != std::string::npos && rest.front() != '[') {
                    // "- key: value" starts a map item; its other keys are indented by 2 more
                    lines[pos].indent = indent + 2;
                    lines[pos].text = rest;
                    node.seq_.push_back(block(indent + 2));
                } else {
                    node.seq_.push_back(scalar(rest));
                    ++pos;
                }
            } else {
                auto c = t.find(':');
                if (c == std::string::npos) fail("expected 'key: value'");
                std::string key = trim(t.substr(0, c)), val = trim(t.substr(c + 1));
                ++pos;
                if (!val.empty()) {
                    node.map_[key] = scalar(val);
                } else if (pos < lines.size() && lines[pos].indent > indent) {
                    node.map_[key] = block(lines[pos].indent);
                } else {
                    node.map_[key] = YamlNode();
                }
                node.order_.push_back(key);
            }
        }
        if (pos < lines.size() && lines[pos].indent > indent) fail("unexpected indentation");
        return node;
    }
};

YamlNode YamlNode::parse(const std::string& text) {
    YamlParser p;
    std::stringstream ss(text);
    std::string raw;
    int number = 0;
    while (std::getline(ss, raw)) {
        ++number;
        std::string s = strip_comment(raw);
        if (trim(s).empty()) continue;
        int indent = 0;
        while (indent < static_cast<int>(s.size()) && s[indent] == ' ') ++indent;
        p.lines.push_back({indent, trim(s), number});
    }
    if (p.lines.empty()) return YamlNode();
    YamlNode root = p.block(p.lines[0].indent);
    if (p.pos != p.lines.size()) p.fail("could not parse the rest of the file");
    return root;
}

YamlNode YamlNode::load_file(const std::string& path) {
    std::ifstream f(path);
    if (!f) throw std::runtime_error("cannot open config: " + path);
    std::stringstream ss;
    ss << f.rdbuf();
    return parse(ss.str());
}

bool YamlNode::has(const std::string& key) const { return kind_ == Map && map_.count(key) > 0; }

const YamlNode& YamlNode::operator[](const std::string& key) const {
    if (kind_ != Map) return null_node();
    auto it = map_.find(key);
    return it == map_.end() ? null_node() : it->second;
}

const YamlNode& YamlNode::operator[](size_t i) const { return kind_ == Seq && i < seq_.size() ? seq_[i] : null_node(); }

size_t YamlNode::size() const { return kind_ == Seq ? seq_.size() : kind_ == Map ? map_.size() : 0; }

double YamlNode::num(double def) const { return kind_ == Scalar && !scalar_.empty() ? std::stod(scalar_) : def; }
int YamlNode::integer(int def) const { return kind_ == Scalar && !scalar_.empty() ? std::stoi(scalar_) : def; }
bool YamlNode::boolean(bool def) const {
    if (kind_ != Scalar) return def;
    return scalar_ == "true" || scalar_ == "yes" || scalar_ == "1" || scalar_ == "on";
}
std::string YamlNode::str(const std::string& def) const { return kind_ == Scalar ? scalar_ : def; }

std::vector<double> YamlNode::nums() const {
    std::vector<double> out;
    if (kind_ == Seq) for (const auto& n : seq_) out.push_back(n.num(0));
    else if (kind_ == Scalar) out.push_back(num(0));
    return out;
}

std::vector<std::string> YamlNode::strs() const {
    std::vector<std::string> out;
    if (kind_ == Seq) for (const auto& n : seq_) out.push_back(n.str(""));
    else if (kind_ == Scalar) out.push_back(scalar_);
    return out;
}

const YamlNode& YamlNode::at(const std::string& dotted) const {
    const YamlNode* cur = this;
    std::stringstream ss(dotted);
    std::string part;
    while (std::getline(ss, part, '.')) cur = &(*cur)[part];
    return *cur;
}

}  // namespace cm
