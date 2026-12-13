package io.github.qilin1066.wiiparty;

import android.content.Context;
import java.io.File;
import java.io.IOException;
import java.nio.file.Path;
import java.util.List;

final class DeviceRecipe {
    private DeviceRecipe() {}

    static File input(Context context) { return LauncherActivity.gameFolder(context); }
    static File identityFile(Context context) { return new File(input(context), "sys/main.dol"); }
    static List<String> compilerFlags() { return List.of(); }

    static void checkDisc(Context context, Path work, File disc) throws IOException, InterruptedException {
        DeviceBuild.run(context, work, "Disc check", List.of(DeviceBuild.tool(context, "qilin_lift").getPath(),
            "identify", disc.getPath(), "--json", "--build", "Wii Party (USA)"));
    }

    static void generate(Context context, File disc, Path kit, Path stage, Path output)
            throws IOException, InterruptedException {
        DeviceBuild.run(context, stage, "Game recompiler", List.of(DeviceBuild.tool(context, "qilin_lift").getPath(),
            "lift", new File(disc, "sys/main.dol").getPath(), "-o", output.toString(), "--plan",
            kit.resolve("plan.tsv").toString(), "--files", "64"));
        DeviceBuild.run(context, stage, "Relocatable modules", List.of(DeviceBuild.tool(context, "qilin_lift").getPath(),
            "lift-rel", new File(disc, "sys/main.dol").getPath(), "--rel", new File(disc, "files/rel").getPath(),
            "--module", "all", "-o", output.resolve("rel").toString(), "--plan", kit.resolve("plan.tsv").toString()));
    }
}
