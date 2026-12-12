#include "domain/statistics/classification_cv.h"
#include "domain/statistics/discriminant.h"

#include <cmath>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>

int main()
{
    using namespace datalab::domain;
    std::cout << std::setprecision(17);
    std::size_t n, p, c;
    bool grouped;
    DiscriminantConfiguration cfg;
    while (std::cin >> cfg.method >> n >> p >> c >> cfg.folds >> cfg.neighbors >> grouped) {
        std::vector<std::size_t> labels(n), groups(grouped ? n : 0);
        std::vector<std::vector<double>> x(n, std::vector<double>(p));
        for (std::size_t i = 0; i < n; ++i) {
            std::cin >> labels[i];
            if (grouped) {
                std::cin >> groups[i];
            }
            for (auto& value : x[i]) {
                std::string token;
                std::cin >> token;
                value = std::stod(token);
            }
        }
        if (!std::cin) {
            return 1;
        }
        if (cfg.method == "lda") {
            std::vector<std::string> names;
            for (std::size_t i = 0; i < c; ++i) {
                names.push_back(std::to_string(i));
            }
            const auto r = statistics::linear_discriminant(labels, x, names);
            if (r.predicted.empty()) {
                std::cout << r.diagnostics.at(0).code << '\n';
                continue;
            }
            std::cout << r.train_accuracy;
            for (auto cls : r.predicted) {
                std::cout << ' ' << cls;
            }
            for (const auto& row : r.class_means) {
                for (const auto mean : row) {
                    std::cout << ' ' << mean;
                }
            }
        } else {
            const auto r = statistics::validate_classifiers(x, labels, groups, cfg);
            if (r.models.empty()) {
                std::cout << r.diagnostics.at(0).code << '\n';
                continue;
            }
            std::cout << r.models.size();
            for (auto fold : r.fold) {
                std::cout << ' ' << fold;
            }
            for (const auto& m : r.models) {
                const auto& s = m.score;
                std::cout << ' ' << s.method << ' ' << s.accuracy << ' ' << s.balanced_accuracy
                          << ' ' << s.macro_f1 << ' ' << s.errors;
                for (auto cls : m.predictions) {
                    std::cout << ' ' << cls;
                }
                for (std::size_t a = 0; a < c; ++a) {
                    const auto& t = m.classes.at(a);
                    std::cout << ' ' << t.support << ' ' << t.predicted << ' ' << t.correct
                              << ' ' << t.recall << ' ' << t.f1;
                    for (std::size_t b = 0; b < c; ++b) {
                        const auto it = m.confusion.find({a, b});
                        std::cout << ' ' << (it == m.confusion.end() ? 0 : it->second);
                    }
                }
            }
        }
        std::cout << '\n';
    }
    return std::cin.eof() ? 0 : 1;
}
