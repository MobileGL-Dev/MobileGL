// MobileGL - MobileGL/MG_Test/Wire/PipeWireReadback.inc
// Copyright (c) 2025-2026 MobileGL-Dev
// Licensed under the GNU Lesser General Public License v3.0:
//   https://www.gnu.org/licenses/gpl-3.0.txt
//   https://www.gnu.org/licenses/lgpl-3.0.txt
// SPDX-License-Identifier: LGPL-3.0-only
// End of Source File Header

TEST_F(PipeWireCodecTest, BufferReadbackReportsTheBackendVerdictInBothRoutes) {
    static const MGPipeResourceOps ops = [] {
        MGPipeResourceOps table{};
        table.Readback = [](MGPipeHandle, const MGPReadback& request) -> Bool { return request.Offset == 0; };
        return table;
    }();
    struct RestoreResourceOps {
        const MGPipeResourceOps* previous = MGPipeGetResourceOps();
        ~RestoreResourceOps() { MGPipeSetResourceOps(previous); }
    } restore;
    MGPipeSetResourceOps(&ops);
    MGPipeInstallMonolithTables();

    Wire2 wire;
    MGPResourceDesc desc{};
    desc.Resource = MakeHandle(34);
    desc.Target = kMGPipeResourceTargetBuffer;
    desc.Width = 8;
    ASSERT_TRUE(MGPipeApplyResourceCreate(desc));
    for (const Uint64 offset : {Uint64{0}, Uint64{4}}) {
        const Bool expected = offset == 0;
        const MGPReadback request{desc.Resource, offset, 4};
        const Uint64 seq = wire.Encoder().EncodeRecord(MGPWireOp::ResourceReadback, &request, sizeof(request));
        ASSERT_NE(seq, kInvalidSeq);
        bool applied = false;
        ASSERT_TRUE(wire.PumpOne(&applied));
        EXPECT_TRUE(applied);
        ASSERT_EQ(wire.Answers().All.size(), seq);
        const auto& reply = wire.Answers().All.back();
        EXPECT_EQ(reply.Seq, seq);
        EXPECT_EQ(reply.Status, expected ? ReplySink::kStatusOk : ReplySink::kStatusDeclined);
        EXPECT_TRUE(reply.Bytes.empty());
        EXPECT_EQ(MGPipeRouteResourceReadback(request), expected);
    }
}
