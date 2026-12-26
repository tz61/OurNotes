#include <doctest.h>

#include "../core/test_helpers.h"
#include "core/json.h"
#include "formats/latex_source.h"

using namespace on;
using namespace on::formats;

TEST_CASE("a paper's LaTeX: one file of many, its sections, without what is of no use to a reader")
{
    std::map<std::string, std::string> files;
    files["main.tex"] = "\\documentclass{article} % a comment\n\\usepackage{ours}\n\\input{macros}\n\\title{On $z$ and \\skill{}}\n"
                        "\\newcommand{\\unused}{U}\n\\begin{document}\n\\maketitle\n\\begin{abstract}We do.\\end{abstract}\n"
                        "\\section{Introduction}\\label{sec:intro}\nWith 50\\% of it. % not this\n% nor this line\nMore.\n\\iffalse hidden \\ifx a\\fi \\fi\n"
                        "\\input{parts/method}\n\\section*{Thanks}\nTo all.\n\\bibliography{x}\n"
                        "\\begin{thebibliography}{9}\\bibitem{a} A. Author.\\end{thebibliography}\n\\appendix\n\\section{Proofs}\nP.\n\\subsection{Of one}\nQ.\n\\end{document}\nafter";
    files["parts/method.tex"] = "\\section[Short]{The \\texorpdfstring{$z$}{z} Method}\nLet $x \\in \\skill$ with \\norm{x}.\\vspace{-2mm}\n\\subsection{Data}\n"
                                "\\begin{figure}[t]\\centering\\begin{tikzpicture}\\draw (0,0) -- (1,1);\\end{tikzpicture}\\includegraphics{a.pdf}"
                                "\\caption{A {nested} caption.}\\label{fig:a}\\end{figure}\n"
                                "\\begin{verbatim}\n100% kept\n\\end{verbatim}\n\\begin{table}\\begin{tabular}{l}1\\end{tabular}\\caption{T}\\end{table}";
    files["macros.tex"] = "\\newcommand{\\skill}{\\mathcal{Z}_{\\sub}}\n\\def\\sub{s}\n\\DeclarePairedDelimiter{\\norm}{\\lVert}{\\rVert}";
    files["ours.sty"] = "\\newcommand{\\fromstyle}[1]{\\textbf{#1}}\n\\def\\section{\\@startsection{section}{1}}";
    files["supplement.tex"] = "\\documentclass{article}\\begin{document}\\section{Other}\\end{document}";
    auto p = readLatex(files);
    std::vector<std::string> names;
    for (auto& s : p.sections)
        names.push_back(s.number + "|" + s.title + "|" + std::to_string(s.level));
    CHECK(names == std::vector<std::string>{"|Abstract|1", "1|Introduction|1", "2|The z Method|1", "2.1|Data|2", "|Thanks|1", "A|Proofs|1", "A.1|Of one|2"});
    for (auto gone : {"not this", "nor this", "hidden", "\\draw", "Author", "after", "\\vspace", "\\maketitle", "\\bibliography", "\\newcommand", "includegraphics"})
        CHECK(p.body.find(gone) == std::string::npos);
    for (auto kept : {"50\\% of it.", "More.", "\\caption{A {nested} caption.}", "\\label{fig:a}", "100% kept", "\\begin{tabular}{l}1", "\\title{On $z$"})
        CHECK(p.body.find(kept) != std::string::npos);
    auto section = [&](const std::string& spec) {
        int n = findSection(p.sections, spec);
        return n < 0 ? std::string("none") : p.body.substr(p.sections[(size_t)n].from, p.sections[(size_t)n].to - p.sections[(size_t)n].from);
    };
    CHECK(section("2").find("\\subsection{Data}") != std::string::npos);
    CHECK(section("2").find("Thanks") == std::string::npos);
    CHECK(section("2.1").find("\\in \\skill") == std::string::npos);
    CHECK(section("abstract") == "\\begin{abstract}We do.\\end{abstract}");
    for (auto spec : {"2", "Section 2", "sec. 2", "II", "method", "\u00a72", "2 The z Method"})
        CHECK(section(spec) == section("2"));
    CHECK(section("Appendix A") == section("Proofs"));
    CHECK(section("9") == "none");
    // the commands used there, and those that they use
    CHECK(macrosFor(p, section("2")) == "\\DeclarePairedDelimiter{\\norm}{\\lVert}{\\rVert}\n\\newcommand{\\skill}{\\mathcal{Z}_{\\sub}}\n\\def\\sub{s}\n");
    CHECK(macrosFor(p, "\\section{x}").empty());
    CHECK(macrosFor(p, "\\fromstyle{x}").find("\\fromstyle") != std::string::npos);

    CHECK_THROWS(readLatex({{"a.sty", "x"}}));
    // odd ones: nothing closed, a file that takes itself in
    CHECK_NOTHROW(readLatex({{"a.tex", "\\documentclass{a}\\begin{document}\\section{open \\begin{figure} \\newcommand{\\x"}}));
    CHECK_NOTHROW(readLatex({{"a.tex", "\\documentclass{a}\\begin{document}\\input{a}\\section{B}"}}));
}

TEST_CASE("arXiv's source is asked for once, and only for what is an ID")
{
    TempDir tmp;
    writeFileAtomic(tmp.path / "2601.00001.json", Json{{"files", {{"main.tex", "\\documentclass{a}"}}}}.dump());
    writeFileAtomic(tmp.path / "hep-th_9901001.json", Json{{"none", "arXiv has only the PDF of it, no LaTeX"}}.dump());
    CHECK(arxivSource("2601.00001", tmp.path).at("main.tex") == "\\documentclass{a}");
    CHECK_THROWS_WITH(arxivSource("hep-th/9901001", tmp.path), "arXiv has only the PDF of it, no LaTeX");
    CHECK(arxivSourceKept("2601.00001", tmp.path));
    CHECK_FALSE(arxivSourceKept("2601.00002", tmp.path));
    for (auto wrong : {"../../etc/passwd", "2601", "x", "2601.00001/../a", ""})
        CHECK_THROWS(arxivSource(wrong, tmp.path));
}
