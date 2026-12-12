#include "precached_weapons.h"

#include "core/encoding.h"
#include "core/files.h"
#include "gsc/ast.h"
#include "util.h"

#include <algorithm>
#include <map>
#include <stdexcept>
#include <vector>

namespace w2b::gsc::port
{
    namespace fs = std::filesystem;

    namespace
    {
        // WaW's precacheitem builtin, and the port's wrapper that takes the WaW weapon name
        const std::set<std::string> PRECACHE_BUILTINS{"precacheitem", "waw_precacheitem"};

        struct Script
        {
            std::string path; // lower case, "\" separated, no extension
            std::vector<Token> tokens;
            Ast ast;
        };

        struct Function
        {
            const Script* script;
            NodeId node;
            std::vector<std::string> params; // lower case
        };

        // "path::name" -> the parameter positions whose argument the function precaches
        using Precaching = std::map<std::string, std::set<std::size_t>>;

        std::vector<Script> LoadScripts(const fs::path& root, const fs::path& folder)
        {
            std::vector<Script> scripts;
            for (const auto& file : files::GlobSuffix(root / folder, ".gsc"))
            {
                Script script;
                auto relative = files::Utf8(file.lexically_relative(root).replace_extension());
                std::replace(relative.begin(), relative.end(), '/', '\\');
                script.path = Lower(relative);
                std::string bytes;
                files::ReadBytes(file, bytes);
                script.tokens = Tokenize(encoding::UniversalNewlines(encoding::Utf8SigReplace(bytes)));
                try
                {
                    script.ast = ParseAst(script.tokens, Dialect::Bo2);
                }
                catch (const GscSyntaxError& error)
                {
                    throw std::runtime_error(files::Utf8(file) + ": " + error.what());
                }
                scripts.push_back(std::move(script));
            }
            return scripts;
        }

        std::map<std::string, Function> Functions(const std::vector<Script>& scripts)
        {
            std::map<std::string, Function> functions;
            for (const auto& script : scripts)
                for (const auto id : script.ast.Functions())
                {
                    const auto& node = script.ast[id];
                    Function function{&script, id, {}};
                    for (const auto kid : node.kids)
                        if (script.ast[kid].kind == NodeKind::Param)
                            function.params.push_back(Lower(script.tokens[script.ast[kid].token].text));
                    functions.emplace(script.path + "::" + Lower(script.tokens[node.token].text), std::move(function));
                }
            return functions;
        }

        template <typename Visit>
        void Walk(const Ast& ast, const NodeId id, const Visit& visit)
        {
            visit(id);
            for (const auto kid : ast[id].kids)
                Walk(ast, kid, visit);
        }

        // The key a call names: a builtin's bare name, or the "path::name" of the script function it calls
        // (unqualified: its own script's, else the one script that defines the name). Empty for [[ pointer ]].
        std::string CalleeKey(const Script& script, const Node& callee, const std::map<std::string, Function>& functions)
        {
            if (callee.kids.size() || callee.kind != NodeKind::Callee)
                return {};
            const auto name = Lower(script.tokens[callee.token].text);
            if (callee.qualifier)
                return Lower(script.tokens[callee.qualifier - 1].text) + "::" + name;
            if (functions.contains(script.path + "::" + name))
                return script.path + "::" + name;
            std::string found;
            for (const auto& [key, _] : functions)
                if (key.ends_with("::" + name))
                {
                    if (!found.empty())
                        return {};
                    found = key;
                }
            return found.empty() ? name : found;
        }

        std::vector<NodeId> Arguments(const Node& call)
        {
            return {call.kids.begin() + (call.method ? 2 : 1), call.kids.end()};
        }

        // the parameter positions `key` precaches; builtins precache their first argument
        const std::set<std::size_t>* PrecachedPositions(const std::string& key, const Precaching& precaching)
        {
            static const std::set<std::size_t> first{0};
            if (const auto it = precaching.find(key); it != precaching.end())
                return &it->second;
            const auto colon = key.rfind(':');
            return PRECACHE_BUILTINS.contains(colon == std::string::npos ? key : key.substr(colon + 1)) ? &first : nullptr;
        }

        template <typename Visit>
        void ForEachPrecachingCall(const Script& script, const NodeId root, const std::map<std::string, Function>& functions, const Precaching& precaching,
                                   const Visit& visit)
        {
            Walk(script.ast, root, [&](const NodeId id) {
                const auto& node = script.ast[id];
                if (node.kind != NodeKind::Call)
                    return;
                const auto* positions = PrecachedPositions(CalleeKey(script, script.ast[node.kids[0]], functions), precaching);
                if (!positions)
                    return;
                const auto args = Arguments(node);
                for (const auto position : *positions)
                    if (position < args.size())
                        visit(script.ast[args[position]]);
            });
        }

        // functions that pass one of their own parameters to a precaching call, to a fixed point
        Precaching PrecachingFunctions(const std::map<std::string, Function>& functions)
        {
            Precaching precaching;
            for (bool grew = true; grew;)
            {
                grew = false;
                for (const auto& [key, function] : functions)
                    ForEachPrecachingCall(*function.script, function.node, functions, precaching, [&](const Node& arg) {
                        if (arg.kind != NodeKind::Local)
                            return;
                        const auto param = std::ranges::find(function.params, Lower(function.script->tokens[arg.token].text));
                        if (param != function.params.end())
                            grew |= precaching[key].insert(static_cast<std::size_t>(param - function.params.begin())).second;
                    });
            }
            return precaching;
        }

        std::string Unquote(const std::string& literal)
        {
            return literal.size() >= 2 && literal.front() == '"' ? literal.substr(1, literal.size() - 2) : literal;
        }
    } // namespace

    std::set<std::string> PrecachedWeapons(const fs::path& root, const fs::path& folder)
    {
        const auto scripts = LoadScripts(root, folder);
        const auto functions = Functions(scripts);
        const auto precaching = PrecachingFunctions(functions);
        std::set<std::string> weapons;
        for (const auto& script : scripts)
            ForEachPrecachingCall(script, script.ast.root, functions, precaching, [&](const Node& arg) {
                if (arg.kind == NodeKind::String)
                    weapons.insert(Lower(Unquote(script.tokens[arg.token].text)));
            });
        return weapons;
    }
} // namespace w2b::gsc::port
