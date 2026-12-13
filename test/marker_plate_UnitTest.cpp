#include "marker_plate.h"
#include "web_dictionaries.h"

#include <BRepBndLib.hxx>
#include <Bnd_Box.hxx>
#include <IFSelect_ReturnStatus.hxx>
#include <Quantity_Color.hxx>
#include <STEPCAFControl_Reader.hxx>
#include <TDF_LabelSequence.hxx>
#include <TDocStd_Document.hxx>
#include <TopAbs_ShapeEnum.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS_Shape.hxx>
#include <XCAFDoc_ColorTool.hxx>
#include <XCAFDoc_DocumentTool.hxx>
#include <XCAFDoc_ShapeTool.hxx>

#include <gtest/gtest.h>

#include <cstdint>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
#include <unistd.h>

TEST(MarkerPlateTest, StepRoundTripPreservesSolidsDimensionsAndColors)
{
    const markerplate::Parameters parameters{0, 50.0, 2.0, 0.4, markerplate::DictionaryType::Aruco4x4_1000, 2.0};
    std::string path = (std::filesystem::temp_directory_path() / "markerplate-step-XXXXXX").string();
    const int fd = mkstemp(path.data());
    ASSERT_GE(fd, 0);
    close(fd);
    struct RemoveFile {
        std::string path;
        ~RemoveFile() { std::filesystem::remove(path); }
    } cleanup{path};
    markerplate::saveStep(path, parameters);

    std::ifstream file(path, std::ios::binary);
    const std::string step{std::istreambuf_iterator<char>{file}, std::istreambuf_iterator<char>{}};
    EXPECT_NE(step.find("AUTOMOTIVE_DESIGN"), std::string::npos);

    STEPCAFControl_Reader reader;
    ASSERT_EQ(reader.ReadFile(path.c_str()), IFSelect_RetDone);
    Handle(TDocStd_Document) document = new TDocStd_Document("MarkerPlate");
    ASSERT_TRUE(reader.Transfer(document));
    const auto shapes = XCAFDoc_DocumentTool::ShapeTool(document->Main());
    const auto colors = XCAFDoc_DocumentTool::ColorTool(document->Main());
    TDF_LabelSequence roots;
    shapes->GetFreeShapes(roots);
    int whiteSolids = 0;
    int blackSolids = 0;
    std::set<std::pair<int, int>> positions;
    const auto blackCells = markerplate::blackCellsForId(parameters.dictionary, parameters.id);
    for (Standard_Integer i = 1; i <= roots.Length(); ++i) {
        const auto label = roots.Value(i);
        Quantity_Color color;
        if (!colors->GetColor(label, XCAFDoc_ColorGen, color) &&
            !colors->GetColor(label, XCAFDoc_ColorSurf, color)) {
            continue;
        }
        const auto shape = shapes->GetShape(label);
        int solidCount = 0;
        for (TopExp_Explorer explorer(shape, TopAbs_SOLID); explorer.More(); explorer.Next()) {
            ++solidCount;
        }
        if (color.Red() > 0.99 && color.Green() > 0.99 && color.Blue() > 0.99) {
            whiteSolids += solidCount;
            Bnd_Box bounds;
            BRepBndLib::Add(shape, bounds);
            Standard_Real x0, y0, z0, x1, y1, z1;
            bounds.Get(x0, y0, z0, x1, y1, z1);
            EXPECT_NEAR(x0, 0.0, 1e-5);
            EXPECT_NEAR(y0, 0.0, 1e-5);
            EXPECT_NEAR(z0, 0.0, 1e-5);
            EXPECT_NEAR(x1, 50.0 * 8.0 / 6.0 + 4.0, 1e-5);
            EXPECT_NEAR(y1, 50.0 * 8.0 / 6.0 + 4.0, 1e-5);
            EXPECT_NEAR(z1, 2.0, 1e-5);
        } else if (color.Red() < 0.01 && color.Green() < 0.01 && color.Blue() < 0.01) {
            blackSolids += solidCount;
            Bnd_Box bounds;
            BRepBndLib::Add(shape, bounds);
            Standard_Real x0, y0, z0, x1, y1, z1;
            bounds.Get(x0, y0, z0, x1, y1, z1);
            EXPECT_NEAR(z0, 2.0, 1e-5);
            EXPECT_NEAR(z1, 2.4, 1e-5);
            EXPECT_NEAR(x1 - x0, 50.0 / 6.0, 1e-5);
            EXPECT_NEAR(y1 - y0, 50.0 / 6.0, 1e-5);
            const int column = static_cast<int>(std::lround((x0 - 2.0) / (50.0 / 6.0))) - 1;
            const int row = 6 - static_cast<int>(std::lround((y0 - 2.0) / (50.0 / 6.0)));
            ASSERT_GE(row, 0);
            ASSERT_LT(row, 6);
            ASSERT_GE(column, 0);
            ASSERT_LT(column, 6);
            if (row > 0 && row < 5 && column > 0 && column < 5) {
                EXPECT_EQ(blackCells[static_cast<std::size_t>((row - 1) * 4 + column - 1)], 1);
            }
            positions.emplace(row, column);
        }
    }
    EXPECT_EQ(whiteSolids, 1);
    EXPECT_EQ(blackSolids, 28);
    EXPECT_EQ(positions.size(), 28u);
}

TEST(MarkerPlateTest, StepRejectsInvalidInput)
{
    EXPECT_THROW((void)markerplate::makeStep({0, 5.0, 2.0, 0.4}), std::invalid_argument);
    EXPECT_THROW((void)markerplate::makeStep({1000, 50.0, 2.0, 0.4}), std::invalid_argument);
    EXPECT_THROW((void)markerplate::makeStep({0, 50.0, 1e-12, 0.4}), std::runtime_error);
}

TEST(MarkerPlateTest, WebDictionariesMatchNativeForEveryId)
{
    std::size_t offset = 0;
    for (const auto& dictionary : markerplate::supportedDictionaries())
    {
        for (int id = 0; id < dictionary.markerCount; ++id)
        {
            ASSERT_EQ(markerplate::blackCellsForId(dictionary.type, id),
                      markerplate::detail::webDictionaryCells(offset, id, dictionary.payloadSize))
                << dictionary.name << " ID " << id;
        }
        offset += static_cast<std::size_t>(dictionary.markerCount);
    }
    EXPECT_EQ(offset, markerplate::detail::WebDictionaryCodes.size());
}

TEST(MarkerPlateTest, MarkerZeroMatchesTheChevArucogenPattern)
{
    const auto blackCells = markerplate::blackCellsForId(markerplate::DictionaryType::Aruco4x4_1000, 0);
    const std::vector<std::uint8_t> expectedBlackCells{
        0, 1, 0, 0,
        1, 0, 1, 0,
        1, 1, 0, 0,
        1, 1, 0, 1
    };
    EXPECT_EQ(blackCells, expectedBlackCells);
}

TEST(MarkerPlateTest, SupportsId999AndRejectsIdsOutsideTheDictionary)
{
    EXPECT_NO_THROW((void)markerplate::blackCellsForId(markerplate::DictionaryType::Aruco4x4_1000, 999));
    EXPECT_THROW((void)markerplate::blackCellsForId(markerplate::DictionaryType::Aruco4x4_1000, -1), std::invalid_argument);
    EXPECT_THROW((void)markerplate::blackCellsForId(markerplate::DictionaryType::Aruco4x4_1000, 1000), std::invalid_argument);
}

TEST(MarkerPlateTest, CreatesTwoMaterialThreeMfPackage)
{
    const auto bytes = markerplate::make3mf({ 0, 50.0, 2.0, 0.4, markerplate::DictionaryType::Aruco4x4_1000 });
    const std::string package(bytes.begin(), bytes.end());

    ASSERT_GE(bytes.size(), 22u);
    EXPECT_EQ(bytes[0], 0x50);
    EXPECT_EQ(bytes[1], 0x4B);
    EXPECT_NE(package.find("[Content_Types].xml"), std::string::npos);
    EXPECT_NE(package.find("_rels/.rels"), std::string::npos);
    EXPECT_NE(package.find("3D/3dmodel.model"), std::string::npos);
    EXPECT_NE(package.find("displaycolor=\"#FFFFFF\""), std::string::npos);
    EXPECT_NE(package.find("displaycolor=\"#000000\""), std::string::npos);
    EXPECT_NE(package.find("ArUco 4x4（1000） marker 0"), std::string::npos);
    EXPECT_NE(package.find("x=\"66.6666667\""), std::string::npos);
    EXPECT_NE(package.find("<components>"), std::string::npos);
}

TEST(MarkerPlateTest, BuildsOneAssemblyContainingBothColoredParts)
{
    const auto bytes = markerplate::make3mf({ 0, 50.0, 2.0, 0.4, markerplate::DictionaryType::Aruco4x4_1000, 2.0 });
    const std::string package(bytes.begin(), bytes.end());

    EXPECT_NE(package.find("<object id=\"2\" type=\"model\" name=\"White base\" pid=\"1\" pindex=\"0\">"),
              std::string::npos);
    EXPECT_NE(package.find("<object id=\"3\" type=\"model\" name=\"Black cell\" pid=\"1\" pindex=\"1\">"),
              std::string::npos);
    EXPECT_NE(package.find("<object id=\"4\" type=\"model\" name=\"Black marker\"><components>"
                           "<component objectid=\"3\" transform=\"1 0 0 0 1 0 0 0 1 10.3333333 52 2\"/>"),
              std::string::npos);
    EXPECT_NE(package.find("<object id=\"5\" type=\"model\" name=\"Marker plate\"><components>"
                           "<component objectid=\"2\"/><component objectid=\"4\"/>"
                           "</components></object>"),
              std::string::npos);
    EXPECT_NE(package.find("<build><item objectid=\"5\"/></build>"), std::string::npos);
}

TEST(MarkerPlateTest, CreatesPackageForId999)
{
    const auto bytes = markerplate::make3mf({ 999, 50.0, 2.0, 0.4, markerplate::DictionaryType::Aruco4x4_1000 });
    const std::string package(bytes.begin(), bytes.end());
    EXPECT_NE(package.find("ArUco 4x4（1000） marker 999"), std::string::npos);
}

TEST(MarkerPlateTest, SizesPlateIncludingMarginForDifferentDictionaries)
{
    for (const auto& [dictionary, expectedMarkerSize] :
        std::vector<std::pair<markerplate::DictionaryType, double>>{
            { markerplate::DictionaryType::Aruco4x4_1000, 37.5 },
            { markerplate::DictionaryType::Aruco7x7_1000, 50.0 * 9.0 / 11.0 }
        })
    {
        const double markerSize = markerplate::markerSizeForPlateSize(dictionary, 50.0);
        EXPECT_NEAR(markerSize, expectedMarkerSize, 1e-10);
        EXPECT_NEAR(markerplate::plateSizeForMarkerSize(dictionary, markerSize), 50.0, 1e-10);
        const auto bytes = markerplate::make3mf({ 0, markerSize, 2.0, 0.4, dictionary });
        const std::string package(bytes.begin(), bytes.end());
        EXPECT_NE(package.find("<vertex x=\"50\""), std::string::npos);
    }

    const auto dictionary = markerplate::DictionaryType::Aruco4x4_1000;
    EXPECT_NO_THROW((void)markerplate::make3mf({
        0, markerplate::markerSizeForPlateSize(dictionary, 8.0), 2.0, 0.4, dictionary }));
    EXPECT_THROW((void)markerplate::make3mf({
        0, markerplate::markerSizeForPlateSize(dictionary, 7.9), 2.0, 0.4, dictionary }), std::invalid_argument);
}

TEST(MarkerPlateTest, AddsExtraMarginToEverySideAndConvertsPlateSizeBackToMarkerSize)
{
    const auto dictionary = markerplate::DictionaryType::Aruco4x4_1000;
    constexpr double markerSize = 50.0;
    constexpr double additionalMargin = 2.0;
    const double expectedPlateSize = markerSize * 8.0 / 6.0 + additionalMargin * 2.0;

    EXPECT_NEAR(
        markerplate::plateSizeForMarkerSize(dictionary, markerSize, additionalMargin), expectedPlateSize, 1e-10);
    EXPECT_NEAR(
        markerplate::markerSizeForPlateSize(dictionary, expectedPlateSize, additionalMargin), markerSize, 1e-10);

    const auto bytes = markerplate::make3mf({ 0, markerSize, 2.0, 0.4, dictionary, additionalMargin });
    const std::string package(bytes.begin(), bytes.end());
    EXPECT_NE(package.find("<vertex x=\"70.6666667\""), std::string::npos);
}

TEST(MarkerPlateTest, SupportsEveryListedDictionary)
{
    for (const auto& dictionary : markerplate::supportedDictionaries())
    {
        const auto blackCells = markerplate::blackCellsForId(dictionary.type, 0);
        EXPECT_EQ(blackCells.size(), static_cast<std::size_t>(dictionary.payloadSize * dictionary.payloadSize));
        EXPECT_EQ(
            markerplate::blackCellsForId(dictionary.type, dictionary.markerCount - 1).size(),
            static_cast<std::size_t>(dictionary.payloadSize * dictionary.payloadSize));
        EXPECT_NO_THROW((void)markerplate::make3mf({ 0, 50.0, 2.0, 0.4, dictionary.type }));
        EXPECT_THROW(
            (void)markerplate::blackCellsForId(dictionary.type, dictionary.markerCount),
            std::invalid_argument);
    }
}

TEST(MarkerPlateTest, Mip36h12IdZeroMatchesThePublishedCode)
{
    const auto blackCells = markerplate::blackCellsForId(markerplate::DictionaryType::Mip36h12, 0);
    const std::vector<std::uint8_t> expectedBlackCells{
        0, 0, 1, 0, 1, 1,
        0, 1, 0, 1, 0, 0,
        1, 0, 0, 1, 1, 1,
        0, 0, 0, 1, 0, 1,
        1, 1, 1, 1, 0, 1,
        1, 0, 0, 0, 1, 0
    };
    EXPECT_EQ(blackCells, expectedBlackCells);
}

TEST(MarkerPlateTest, AprilTagIdZeroMatchesTheChevArucoGenOrientation)
{
    const std::vector<std::pair<markerplate::DictionaryType, std::vector<std::string>>> patterns{
        { markerplate::DictionaryType::AprilTag16h5, { "1101", "1100", "1110", "0100" } },
        { markerplate::DictionaryType::AprilTag25h9, { "01010", "10100", "01101", "00000", "01110" } },
        { markerplate::DictionaryType::AprilTag36h10, { "111000", "110101", "011011", "010101", "100101", "111000" } },
        { markerplate::DictionaryType::AprilTag36h11, { "001010", "100010", "100111", "010111", "101001", "111011" } }
    };

    for (const auto& [dictionary, rows] : patterns)
    {
        std::vector<std::uint8_t> expectedBlackCells;
        for (const auto& row : rows)
        {
            for (const char cell : row)
            {
                expectedBlackCells.push_back(static_cast<std::uint8_t>(cell == '1'));
            }
        }
        EXPECT_EQ(markerplate::blackCellsForId(dictionary, 0), expectedBlackCells);
    }
}

TEST(MarkerPlateTest, RejectsInvalidDimensions)
{
    EXPECT_THROW(markerplate::make3mf({ 0, 5.0, 2.0, 0.4 }), std::invalid_argument);
    EXPECT_THROW(markerplate::make3mf({ 0, 50.0, 0.0, 0.4 }), std::invalid_argument);
    EXPECT_THROW(markerplate::make3mf({ 0, 50.0, 2.0, 0.0 }), std::invalid_argument);
    EXPECT_THROW(markerplate::make3mf({ 0, 50.0, 2.0, 0.4, markerplate::DictionaryType::Aruco4x4_1000, -1.0 }),
                 std::invalid_argument);
}
