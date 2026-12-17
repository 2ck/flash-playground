#pragma once

#include "util/logger.hpp"

#include <string>
#include <unordered_map>
#include <variant>
#include <vector>
#include <yaml-cpp/yaml.h>

class BenchConfig {
  public:
    struct Variable {
        std::string default_value;
    };

    struct Fixture {
        std::string prefill;
        bool keep = true;
    };
    struct PresetFixture {
        std::string preset_name;
    };

    enum step_type { ACTION, MEASURE, REPEAT, FOREACH };

    struct Step {
        enum step_type type = ACTION;

        std::string action;
        std::unordered_map<std::string, std::string> args;

        std::string repeat_count;

        std::string foreach_variable;
        std::vector<std::string> foreach_values;

        std::vector<struct Step> children;
    };

    struct Run {
        std::string name;

        typedef std::variant<std::monostate, Fixture, PresetFixture> fixture_t;
        fixture_t fixture;

        std::vector<struct Step> steps;
    };

    std::vector<std::string> file_systems;
    std::unordered_map<std::string, std::string> variables;
    std::vector<std::string> outputs;
    std::vector<struct Run> runs;

    bool dry_run = false;

    BenchConfig(const char *file_name) {
        YAML::Node root = YAML::LoadFile(file_name);

        if (YAML::Node node = root["file_systems"]) {
            if (node.IsSequence()) {
                for (const YAML::Node &fs : node) {
                    file_systems.push_back(fs.as<std::string>());
                }
            } else {
                file_systems = split_list(node.as<std::string>());
            }
        } else {
            // default value
            file_systems = {"LFS"};
        }
        // env can override yaml
        if (const char *fs = std::getenv("FILE_SYSTEMS")) {
            file_systems = split_list(fs);
        }

        set_variable_defaults();
        if (root["variables"]) {
            parse_variables(root["variables"]);
        }
        override_variables_from_env();

        if (root["outputs"]) {
            for (const YAML::Node &output : root["outputs"]) {
                outputs.push_back(output.as<std::string>());
            }
            if (output_active("csv") && !output_active("trace")) {
                LOG_WARN("FIXME: no csv data without trace output");
            }
        }

        for (const YAML::Node &node : root["runs"]) {
            runs.push_back(parse_run(node));
        }
    }

    // expand a ${something} variable replacement to its value(s)
    std::string expand(const std::string &value) {
        std::string result = value;
        size_t pos = 0;

        while ((pos = result.find("${", pos)) != std::string::npos) {
            size_t end = result.find('}', pos + 2);

            if (end == std::string::npos) {
                LOG_ERR("unterminated variable in '%s'", value.c_str());
                return "";
            }

            std::string name = result.substr(pos + 2, end - pos - 2);

            auto variable = variables.find(name);

            if (variable == variables.end()) {
                LOG_ERR("unknown benchmark variable '%s'", name.c_str());
                return "";
            }

            result.replace(pos, end - pos + 1, variable->second);

            pos += variable->second.size();
        }

        return result;
    }

    // convert a comma-separateed list of values into a vector
    static std::vector<std::string> split_list(const std::string &value) {
        std::vector<std::string> result;
        size_t start = 0;

        while (start <= value.size()) {
            size_t end = value.find(',', start);
            std::string item = value.substr(start, end - start);

            // skip spaces and tabs
            size_t first = item.find_first_not_of(" \t");
            size_t last = item.find_last_not_of(" \t");

            if (first != std::string::npos) {
                result.push_back(item.substr(first, last - first + 1));
            }

            if (end == std::string::npos) {
                break;
            }

            start = end + 1;
        }
        return result;
    }

    bool output_active(const char *name) {
        for (const std::string &output : this->outputs) {
            if (output == name) {
                return true;
            }
        }

        return false;
    }

  private:
    void set_variable_defaults() {
        variables["ops"] = "read,write,compress";

        variables["use_snapshots"] = "false";

        variables["file_size"] = "1024";
        variables["iterations"] = "4";
        variables["keep_files"] = "true";

        variables["read_chunk_size"] = "256";
        variables["write_chunk_size"] = "256";

        variables["read_access_type"] = "seq";
        variables["write_access_type"] = "seq";
    }

    void parse_variables(const YAML::Node &node) {
        for (const auto &entry : node) {
            // values can be a yaml sequence [like, this] or a comma-separated
            // string "like,this". variables that are lists are stored in the
            // latter format here
            const auto values = entry.second;
            std::string split = "";
            if (values.IsSequence()) {
                for (const auto &v : values) {
                    if (split != "") {
                        split += ",";
                    }
                    split += v.as<std::string>();
                }
            } else {
                split = values.as<std::string>();
            }
            variables[entry.first.as<std::string>()] = split;
        }
    }

    void override_variables_from_env() {
        if (const char *ops = std::getenv("OPS")) {
            variables["ops"] = std::string(ops);
        }

        if (const char *use_snapshots = std::getenv("USE_SNAPSHOTS")) {
            variables["use_snapshots"] = std::string(use_snapshots);
        }

        if (const char *file_size = std::getenv("FILE_SIZE")) {
            variables["file_size"] = std::string(file_size);
        }

        if (const char *iterations = std::getenv("ITERATIONS")) {
            variables["iterations"] = std::string(iterations);
        }

        if (const char *keep_files = std::getenv("KEEP_FILES")) {
            variables["keep_files"] = std::string(keep_files);
        }

        if (const char *chunk_size = std::getenv("CHUNK_SIZE")) {
            variables["read_chunk_size"] = std::string(chunk_size);
            variables["write_chunk_size"] = std::string(chunk_size);
        }
    }

    // a run is the top-level execution unit
    struct Run parse_run(const YAML::Node &node) {
        struct Run run;

        if (node["name"]) {
            run.name = node["name"].as<std::string>();
        } else {
            run.name = "";
        }

        if (node["fixture"]) {
            run.fixture = parse_fixture(node["fixture"]);
        }

        run.steps = parse_steps(node["steps"]);
        return run;
    }

    // set up before the run, i.e. flash pre-fill
    Run::fixture_t parse_fixture(const YAML::Node &node) {
        if (!node["type"]) {
            LOG_ERR("missing fixture type");
            return {};
        }

        std::string fixture_type = node["type"].as<std::string>();
        if (fixture_type == "fill_percent") {
            struct Fixture fixture;
            if (node["prefill"]) {
                fixture.prefill = expand(node["prefill"].as<std::string>());
            }

            if (node["keep"]) {
                fixture.keep = node["keep"].as<bool>();
            }
            return fixture;
        } else if (fixture_type == "preset") {
            struct PresetFixture fixture;
            if (node["preset"]) {
                std::string preset = node["preset"].as<std::string>();
                fixture.preset_name = preset;
                return fixture;
            } else {
                LOG_ERR("no preset name provided for fixture");
                return {};
            }
        } else {
            LOG_ERR("invalid fixture type '%s'", fixture_type.c_str());
            return {};
        }
    }

    std::vector<struct Step> parse_steps(const YAML::Node &node) {
        std::vector<struct Step> steps;

        for (const YAML::Node &child : node) {
            steps.push_back(parse_step(child));
        }

        return steps;
    }

    struct Step parse_step(const YAML::Node &node) {
        struct Step step;

        // trivial node, just a single operation
        if (node.IsScalar()) {
            step.type = ACTION;
            step.action = node.as<std::string>();
            if (step.action != "chip_erase" && step.action != "load_fixture" &&
                step.action != "mount" && step.action != "unmount" &&
                step.action != "verify") {
                LOG_WARN("unknown action '%s'", step.action.c_str());
            }
            return step;
        }

        auto entry = node.begin();
        std::string name = entry->first.as<std::string>();
        YAML::Node value = entry->second;

        if (name == "foreach") {
            step.type = FOREACH;
            step.foreach_variable = value["variable"].as<std::string>();

            YAML::Node values = value["values"];

            if (values.IsSequence()) {
                // something like "values: [1, 2, 3]"
                for (const YAML::Node &item : values) {
                    step.foreach_values.push_back(item.as<std::string>());
                }
            } else if (values.IsMap() && values["range"]) {
                // something like
                // values:
                //   range: [1, 3]
                //   step: 1 #optional

                YAML::Node range = values["range"];
                if (!range.IsSequence() || range.size() != 2) {
                    LOG_ERR("range must contain exactly two values");
                }

                size_t start = range[0].as<size_t>();
                size_t end = range[1].as<size_t>();
                size_t step_size =
                    values["step"] ? values["step"].as<size_t>() : 1;

                for (size_t i = start; i <= end; i += step_size) {
                    step.foreach_values.push_back(std::to_string(i));
                }
            } else {
                step.foreach_values.push_back(values.as<std::string>());
            }

            step.children = parse_steps(value["steps"]);
            return step;
        }

        if (name == "measure") {
            step.type = MEASURE;
            step.children = parse_steps(value);
            return step;
        }

        if (name == "repeat") {
            step.type = REPEAT;
            step.repeat_count = expand(value["count"].as<std::string>());
            step.children = parse_steps(value["steps"]);
            return step;
        }

        if (name == "invoke") {
            step.type = ACTION;
            step.action = name;

            if (value && value.IsMap()) {
                for (const auto &arg : value) {
                    step.args[arg.first.as<std::string>()] =
                        arg.second.as<std::string>();
                }
            }
            return step;
        }

        if (name == "flip_bit") {
            step.type = ACTION;
            step.action = name;
            step.args["location"] = value["location"].as<std::string>();
            if (value["burst_length"]) {
                step.args["burst_length"] =
                    value["burst_length"].as<std::string>();
            } else {
                LOG_WARN("flip_bit has no burst_length, using 1 as default");
                step.args["burst_length"] = "1";
            }
            return step;
        }

        if (name == "flip_random_bits") {
            step.type = ACTION;
            step.action = name;
            if (value["count"]) {
                step.args["count"] = value["count"].as<std::string>();
            } else {
                LOG_ERR("no bit flip count provided for %s, nop", name.c_str());
                step.args["count"] = "0";
            }
            if (value["burst_length"]) {
                step.args["burst_length"] =
                    value["burst_length"].as<std::string>();
            } else {
                step.args["burst_length"] = "1";
            }
            return step;
        }

        LOG_ERR("unhandled operation, name '%s'", name.c_str());
        return {};
    }
};
