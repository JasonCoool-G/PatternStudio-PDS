#include "business_workflow_suite.hpp"
#include "pds_ui/fluent_theme.hpp"
#include "pds_ui/main_window.hpp"

#include <QApplication>
#include <iostream>

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    pds::ui::FluentTheme::applyToApplication(&app);

    pds::ui::MainWindow win;
    win.loadSamplePattern(1);
    win.resize(1440, 900);

    const auto rep = runBusinessWorkflowSuite(&win);
    for (const auto& st : rep.stages) {
        std::cout << "[" << (st.passed ? "PASS" : "FAIL") << "] Stage "
                  << st.stage << " " << st.name << " | " << st.detail << "\n";
    }
    std::cout << "\nBusiness Workflow Summary: " << rep.passedCount << " / " << rep.totalCount << " passed.\n";
    return (rep.passedCount == rep.totalCount) ? 0 : 1;
}
