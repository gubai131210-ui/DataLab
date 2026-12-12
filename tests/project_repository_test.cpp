#include "infrastructure/project_repository.h"

#include <QDir>
#include <QFile>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include "infrastructure/output_serialization.h"
#include <QtTest/QtTest>

class ProjectRepositoryTest final : public QObject {
    Q_OBJECT

private slots:
    void initializesSchemaVersion();
    void rejectsIncompleteAndMalformedProjects();
    void invalidProjectDoesNotReplaceActiveData();
    void failedWritePreservesPreviousVersion();
    void zeroColumnsAndTruncatedRows();
    void preservesRowIdentityAndInteractionPolicy();
    void savesAndLoadsOtherWorksheets();
    void resavingWithoutOtherWorksheetsRemovesThem();
};

namespace {

QString temporary_project_path()
{
    QTemporaryFile project(QDir::tempPath() + QStringLiteral("/datalab-project-XXXXXX.dlab"));
    project.setAutoRemove(false);
    if (!project.open()) {
        return {};
    }
    const QString path = project.fileName();
    project.close();
    return path;
}

datalab::domain::DataTable make_table(const std::string& name, const std::string& first_value)
{
    datalab::domain::DataTable table;
    table.name = name;
    table.columns = {"A", "B|x"};
    table.rows = {{first_value, "1|2"}, {"back\\slash", ""}};
    return table;
}

bool execute_sql(const QString& path, const QString& sql)
{
    const QString name = QStringLiteral("project_fixture");
    bool ok = false;
    {
        auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name);
        db.setDatabaseName(path);
        if (db.open()) {
            QSqlQuery query(db);
            ok = query.exec(sql);
        }
    }
    QSqlDatabase::removeDatabase(name);
    return ok;
}

}  // namespace

void ProjectRepositoryTest::invalidProjectDoesNotReplaceActiveData()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto path = dir.filePath(QStringLiteral("未完成项目.dlab"));
    datalab::infrastructure::ProjectRepository repository;
    auto active = make_table("正在编辑", "12");
    std::vector<datalab::domain::CleaningOperation> operations(1);
    std::vector<datalab::domain::OutputPage> pages(1);
    pages[0].id = "keep";
    QString error;
    QVERIFY(!repository.load(path, &active, &operations, &pages, &error));
    QVERIFY(!QFile::exists(path));
    QVERIFY(repository.save(path, make_table("损坏样本", "30"), {}, pages, &error));
    QVERIFY(execute_sql(path, QStringLiteral("UPDATE output_pages SET payload = '{'")));
    const auto before = QSqlDatabase::connectionNames().size();
    QVERIFY(!repository.load(path, &active, &operations, &pages, &error));
    QVERIFY(!error.isEmpty());
    QCOMPARE(active.name, std::string("正在编辑"));
    QCOMPARE(pages.size(), std::size_t{1});
    QCOMPARE(pages.front().id, std::string("keep"));
    QCOMPARE(operations.size(), std::size_t{1});
    QCOMPARE(QSqlDatabase::connectionNames().size(), before);
}

void ProjectRepositoryTest::zeroColumnsAndTruncatedRows()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto path = dir.filePath(QStringLiteral("空行.dlab"));
    datalab::infrastructure::ProjectRepository repository;
    datalab::domain::DataTable active;
    active.rows.resize(2);
    datalab::infrastructure::ProjectWorksheet other;
    other.table = make_table("工作表1", "2");
    QString error;
    QVERIFY(repository.save(path, active, {}, {}, {other}, &error));
    datalab::domain::DataTable loaded;
    std::vector<datalab::domain::CleaningOperation> operations;
    std::vector<datalab::infrastructure::ProjectWorksheet> others;
    QVERIFY(repository.load(path, &loaded, &operations, nullptr, &others, &error));
    QCOMPARE(loaded.name, std::string("工作表2"));
    QCOMPARE(loaded.rows, active.rows);
    QVERIFY(execute_sql(path, QStringLiteral("DELETE FROM extra_worksheet_rows WHERE row_number = 1")));
    QVERIFY(!repository.load(path, &loaded, &operations, nullptr, &others, &error));
    QCOMPARE(others.size(), std::size_t{1});
    QCOMPARE(others.front().table.rows.size(), std::size_t{2});
}

void ProjectRepositoryTest::failedWritePreservesPreviousVersion()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto path = dir.filePath(QStringLiteral("原始数据.dlab"));
    datalab::infrastructure::ProjectRepository repository;
    QString error;
    QVERIFY(repository.save(path, make_table("保存前", "12"), {}, &error));
    auto invalid = make_table("太宽", "2");
    invalid.rows.front().push_back("extra");
    QVERIFY(!repository.save(path, invalid, {}, &error));
    auto same = make_table("主表", "3");
    datalab::infrastructure::ProjectWorksheet duplicate;
    duplicate.table = same;
    QVERIFY(!repository.save(path, same, {}, {}, {duplicate}, &error));
    same.row_ids = {42, 42};
    QVERIFY(!repository.save(path, same, {}, &error));
    QVERIFY(execute_sql(path, QStringLiteral(
        "CREATE TRIGGER no_write BEFORE INSERT ON raw_rows BEGIN SELECT RAISE(ABORT,'stop'); END")));
    QVERIFY(!repository.save(path, make_table("保存后", "99"), {}, &error));
    datalab::domain::DataTable loaded;
    std::vector<datalab::domain::CleaningOperation> operations;
    QVERIFY(repository.load(path, &loaded, &operations, &error));
    QCOMPARE(loaded.name, std::string("保存前"));
    QCOMPARE(loaded.rows.front().front(), std::string("12"));
    QVERIFY(execute_sql(path, QStringLiteral("PRAGMA user_version = 77")));
    QVERIFY(!repository.save(path, make_table("新数据", "99"), {}, &error));
    QVERIFY(!repository.load(path, &loaded, &operations, &error));
    const auto other = dir.filePath(QStringLiteral("普通数据库.dlab"));
    QVERIFY(execute_sql(other, QStringLiteral("CREATE TABLE unrelated (id INTEGER)")));
    QVERIFY(!repository.save(other, loaded, {}, &error));
}

void ProjectRepositoryTest::preservesRowIdentityAndInteractionPolicy()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto path = dir.filePath(QStringLiteral("追溯.dlab"));
    datalab::infrastructure::ProjectRepository repository;
    auto active = make_table("主表", "1");
    active.row_ids = {42, 9007199254740993ULL};
    datalab::infrastructure::ProjectWorksheet second;
    second.table = make_table("副表", "2");
    second.table.row_ids = {70, 31};
    datalab::domain::OutputPage page;
    page.id = "gage_rr";
    page.configuration.chart_type = "gage_rr";
    page.dialog_record.emplace().command_id = "gage_rr";
    page.configuration.msa.gage_keep_interaction = true;
    QString error;
    QVERIFY(repository.save(path, active, {}, {page}, {second}, &error));
    datalab::domain::DataTable loaded;
    std::vector<datalab::domain::CleaningOperation> operations;
    std::vector<datalab::domain::OutputPage> pages;
    std::vector<datalab::infrastructure::ProjectWorksheet> others;
    QVERIFY(repository.load(path, &loaded, &operations, &pages, &others, &error));
    QCOMPARE(loaded.row_ids, active.row_ids);
    QCOMPARE(others.size(), std::size_t{1});
    QCOMPARE(others.front().table.row_ids, second.table.row_ids);
    QCOMPARE(pages.size(), std::size_t{1});
    QVERIFY(pages.front().configuration.msa.gage_keep_interaction);
    QVERIFY(execute_sql(path, QStringLiteral("UPDATE extra_worksheets SET columns_json = '{'")));
    pages.front().id = "prior";
    others.front().table.name = "正在编辑";
    QVERIFY(!repository.load(path, &loaded, &operations, &pages, &others, &error));
    QCOMPARE(pages.size(), std::size_t{1});
    QCOMPARE(pages.front().id, std::string("prior"));
    QCOMPARE(others.size(), std::size_t{1});
    QCOMPARE(others.front().table.name, std::string("正在编辑"));
    for (bool keep : {false, true}) {
        page.configuration.msa.gage_keep_interaction = keep;
        // Model selection must follow the chosen policy, not the outcome for one data set.
        page.facts.msa.emplace().interaction_retained = true;
        const auto restored = datalab::infrastructure::output_page_from_json(
            datalab::infrastructure::output_page_to_json(page));
        QCOMPARE(restored.configuration.msa.gage_keep_interaction, keep);
        QVERIFY(restored.dialog_record.has_value());
        QVERIFY(restored.dialog_record->input_texts.count("gage_interaction") == 1);
        QCOMPARE(restored.dialog_record->input_texts.at("gage_interaction"),
                 std::string(keep ? "keep" : "auto"));
    }
}

void ProjectRepositoryTest::rejectsIncompleteAndMalformedProjects()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    datalab::infrastructure::ProjectRepository repository;
    auto source = make_table("源数据", "25");
    source.rows.push_back({});
    source.rows.push_back({""});
    source.rows.push_back({"中文\n第二行", "引号\"|反斜杠\\"});
    // The worksheet always materializes short rows as full-width rows of missing cells.
    auto expected = source.rows;
    expected[2] = {"", ""};
    expected[3] = {"", ""};
    auto current = make_table("正在编辑", "99");
    std::vector<datalab::domain::CleaningOperation> operations;
    QString error;
    const QStringList corruptions{
        QStringLiteral("DELETE FROM project_meta WHERE key='row_count'"),
        QStringLiteral("DELETE FROM project_meta WHERE key='row_ids'"),
        QStringLiteral("DROP TABLE extra_worksheet_rows"),
        QStringLiteral("UPDATE raw_rows SET values_json='[123]' WHERE row_number=0"),
        QStringLiteral("UPDATE raw_rows SET values_json='[' WHERE row_number=1")};
    for (qsizetype i = 0; i < corruptions.size(); ++i) {
        const auto file = dir.filePath(QStringLiteral("数据%1.dlab").arg(i));
        QVERIFY2(repository.save(file, source, {}, &error), qPrintable(error));
        datalab::domain::DataTable restored;
        QVERIFY2(repository.load(file, &restored, &operations, &error), qPrintable(error));
        QCOMPARE(restored.rows, expected);
        QVERIFY(execute_sql(file, corruptions.at(i)));
        QFile original(file);
        QVERIFY(original.open(QIODevice::ReadOnly));
        const QByteArray bytes = original.readAll();
        original.close();
        QVERIFY(!repository.load(file, &current, &operations, &error));
        QCOMPARE(current.name, std::string("正在编辑"));
        QVERIFY(original.open(QIODevice::ReadOnly));
        QCOMPARE(original.readAll(), bytes);
    }
}

void ProjectRepositoryTest::initializesSchemaVersion()
{
    QTemporaryFile project(QDir::tempPath() + QStringLiteral("/datalab-project-XXXXXX.dlab"));
    project.setAutoRemove(false);
    QVERIFY(project.open());
    const QString path = project.fileName();
    project.close();

    datalab::infrastructure::ProjectRepository repository;
    datalab::domain::DataTable table;
    QString error;
    QVERIFY2(repository.save(path, table, {}, &error), qPrintable(error));

    const QString connection_name = QStringLiteral("schema_check");
    {
        QSqlDatabase database = QSqlDatabase::addDatabase(
            QStringLiteral("QSQLITE"), connection_name);
        database.setDatabaseName(path);
        QVERIFY(database.open());
        QSqlQuery query(database);
        QVERIFY(query.exec(QStringLiteral("PRAGMA user_version")));
        QVERIFY(query.next());
        QCOMPARE(query.value(0).toInt(), 2);
        database.close();
    }
    QSqlDatabase::removeDatabase(connection_name);
    QFile::remove(path);
}

void ProjectRepositoryTest::savesAndLoadsOtherWorksheets()
{
    const QString path = temporary_project_path();
    QVERIFY(!path.isEmpty());
    datalab::infrastructure::ProjectRepository repository;
    const auto active = make_table("当前表", "10");
    datalab::infrastructure::ProjectWorksheet second;
    second.table = make_table("第二张", "20");
    datalab::domain::CleaningOperation exclusion;
    exclusion.operation = "exclude_rows";
    exclusion.reason = "手工排除";
    exclusion.affected_rows = {1};
    second.operations = {exclusion};
    datalab::infrastructure::ProjectWorksheet third;
    third.table = make_table("第三张", "30");

    QString error;
    QVERIFY2(repository.save(path, active, {}, {}, {second, third}, &error), qPrintable(error));

    datalab::domain::DataTable loaded;
    std::vector<datalab::domain::CleaningOperation> operations;
    std::vector<datalab::domain::OutputPage> pages;
    std::vector<datalab::infrastructure::ProjectWorksheet> others;
    QVERIFY2(repository.load(path, &loaded, &operations, &pages, &others, &error),
             qPrintable(error));
    QCOMPARE(loaded.name, std::string{"当前表"});
    QCOMPARE(loaded.rows, active.rows);
    QCOMPARE(others.size(), std::size_t{2});
    QCOMPARE(others[0].table.name, std::string{"第二张"});
    QCOMPARE(others[0].table.columns, second.table.columns);
    QCOMPARE(others[0].table.rows, second.table.rows);
    QCOMPARE(others[0].operations.size(), std::size_t{1});
    QCOMPARE(others[0].operations[0].operation, std::string{"exclude_rows"});
    QCOMPARE(others[0].operations[0].reason, std::string{"手工排除"});
    QCOMPARE(others[0].operations[0].affected_rows, std::vector<std::size_t>{1});
    QCOMPARE(others[1].table.name, std::string{"第三张"});
    QCOMPARE(others[1].table.rows.front().front(), std::string{"30"});
    QVERIFY(others[1].operations.empty());

    // 按需仅加载当前工作表。
    datalab::domain::DataTable active_only;
    QVERIFY(repository.load(path, &active_only, &operations, &pages, &error));
    QCOMPARE(active_only.rows, active.rows);
    QFile::remove(path);
}

void ProjectRepositoryTest::resavingWithoutOtherWorksheetsRemovesThem()
{
    const QString path = temporary_project_path();
    QVERIFY(!path.isEmpty());
    datalab::infrastructure::ProjectRepository repository;
    datalab::infrastructure::ProjectWorksheet second;
    second.table = make_table("第二张", "20");
    QString error;
    QVERIFY2(repository.save(path, make_table("当前表", "10"), {}, {}, {second}, &error),
             qPrintable(error));
    // 保存单表项目时不保留已移除的附表。
    QVERIFY2(repository.save(path, make_table("当前表", "11"), {}, {}, &error), qPrintable(error));

    datalab::domain::DataTable loaded;
    std::vector<datalab::domain::CleaningOperation> operations;
    std::vector<datalab::domain::OutputPage> pages;
    std::vector<datalab::infrastructure::ProjectWorksheet> others;
    QVERIFY(repository.load(path, &loaded, &operations, &pages, &others, &error));
    QCOMPARE(loaded.rows.front().front(), std::string{"11"});
    QVERIFY(others.empty());
    QFile::remove(path);
}

QTEST_MAIN(ProjectRepositoryTest)
#include "project_repository_test.moc"
