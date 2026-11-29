package top.mobilegl.plugin;

import android.app.Activity;
import android.app.AlertDialog;
import android.os.Bundle;
import android.text.Editable;
import android.text.InputType;
import android.text.TextWatcher;
import android.view.ViewGroup;
import android.widget.ArrayAdapter;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ListView;
import android.widget.SearchView;

import java.io.BufferedReader;
import java.io.IOException;
import java.io.InputStreamReader;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

final class EnvironmentOptions {
    private static final String INHERIT = "Inherit";
    private static final String UNSET = "Unset";
    private static final String CUSTOM = "Custom value…";

    private final Activity activity;
    private final Runnable changed;
    private final List<Option> catalog = new ArrayList<>();
    private final Bundle overrides = new Bundle();

    EnvironmentOptions(Activity activity, Runnable changed) {
        this.activity = activity;
        this.changed = changed;
        try (BufferedReader reader = new BufferedReader(new InputStreamReader(
                activity.getAssets().open("test-environment.tsv"), StandardCharsets.UTF_8))) {
            for (String line; (line = reader.readLine()) != null;) {
                int tab = line.indexOf('	');
                if (tab >= 0) catalog.add(new Option(line.substring(0, tab), line.substring(tab + 1)));
            }
        } catch (IOException ignored) {
            catalog.clear();
        }
    }

    Bundle snapshot() {
        return new Bundle(overrides);
    }

    void restore(Bundle state) {
        if (state != null) overrides.putAll(state);
    }

    void show() {
        if (catalog.isEmpty()) {
            new AlertDialog.Builder(activity).setMessage("Environment options unavailable")
                    .setPositiveButton("Close", null).show();
            return;
        }
        LinearLayout panel = new LinearLayout(activity);
        panel.setOrientation(LinearLayout.VERTICAL);
        SearchView search = new SearchView(activity);
        search.setQueryHint("Search variables");
        panel.addView(search);
        ListView list = new ListView(activity);
        int listHeight = activity.getResources().getDisplayMetrics().heightPixels / 2;
        panel.addView(list, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, listHeight));
        List<Option> visible = new ArrayList<>();
        ArrayAdapter<String> adapter = new ArrayAdapter<>(activity, android.R.layout.simple_list_item_1);
        list.setAdapter(adapter);
        Runnable refresh = () -> {
            String query = search.getQuery().toString().trim().toUpperCase(Locale.ROOT);
            visible.clear();
            adapter.setNotifyOnChange(false);
            adapter.clear();
            for (Option option : catalog) {
                if (!option.name.contains(query)) continue;
                visible.add(option);
                adapter.add(option.name + "\n" + state(option));
            }
            adapter.notifyDataSetChanged();
        };
        search.setOnQueryTextListener(new SearchView.OnQueryTextListener() {
            @Override public boolean onQueryTextSubmit(String query) { return false; }
            @Override public boolean onQueryTextChange(String query) {
                refresh.run();
                return true;
            }
        });
        list.setOnItemClickListener((parent, view, position, id) -> edit(visible.get(position), refresh));
        refresh.run();
        new AlertDialog.Builder(activity).setTitle("Environment").setView(panel)
                .setPositiveButton("Done", null).show();
    }

    private String state(Option option) {
        if (!overrides.containsKey(option.name)) return INHERIT;
        String value = overrides.getString(option.name);
        if (value == null) return UNSET;
        if (option.name.endsWith("_TOKEN")) return "Set";
        if (value.isEmpty()) return "Empty value";
        int index = option.values.indexOf(value);
        return index < 0 ? value : option.labels.get(index);
    }

    private void edit(Option option, Runnable refresh) {
        List<String> labels = new ArrayList<>();
        labels.add(INHERIT);
        labels.add(UNSET);
        labels.addAll(option.labels);
        labels.add(CUSTOM);
        String value = overrides.getString(option.name);
        int current = !overrides.containsKey(option.name) ? 0 : value == null ? 1 : option.values.indexOf(value) + 2;
        if (current == 1 && value != null) current = labels.size() - 1;
        new AlertDialog.Builder(activity).setTitle(option.name)
                .setSingleChoiceItems(labels.toArray(new String[0]), current, (dialog, position) -> {
                    dialog.dismiss();
                    if (position == 0) overrides.remove(option.name);
                    else if (position == 1) overrides.putString(option.name, null);
                    else if (position == labels.size() - 1) {
                        editValue(option, refresh, value);
                        return;
                    } else overrides.putString(option.name, option.values.get(position - 2));
                    updated(refresh);
                }).setNegativeButton("Cancel", null).show();
    }

    private void editValue(Option option, Runnable refresh, String current) {
        EditText value = new EditText(activity);
        value.setSingleLine();
        value.setHint("Value");
        value.setInputType(option.numeric ? InputType.TYPE_CLASS_NUMBER
                : InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
        value.setText(current);
        AlertDialog dialog = new AlertDialog.Builder(activity).setTitle(option.name).setView(value)
                .setNegativeButton("Cancel", null).setPositiveButton("Set", (ignored, position) -> {
                    overrides.putString(option.name, value.getText().toString());
                    updated(refresh);
                }).show();
        Runnable validate = () -> {
            String text = value.getText().toString();
            dialog.getButton(AlertDialog.BUTTON_POSITIVE).setEnabled(text.length() <= 4096 && text.indexOf(0) < 0);
        };
        value.addTextChangedListener(new TextWatcher() {
            @Override public void beforeTextChanged(CharSequence s, int start, int count, int after) {}
            @Override public void onTextChanged(CharSequence s, int start, int before, int count) { validate.run(); }
            @Override public void afterTextChanged(Editable s) {}
        });
        validate.run();
    }

    private void updated(Runnable refresh) {
        refresh.run();
        changed.run();
    }

    private static final class Option {
        final String name;
        final boolean numeric;
        final List<String> labels = new ArrayList<>();
        final List<String> values = new ArrayList<>();

        Option(String name, String type) {
            this.name = name;
            numeric = type.equals("number");
            if (type.isEmpty() || numeric) return;
            for (String choice : type.split("[|]")) {
                int equals = choice.indexOf('=');
                labels.add(equals < 0 ? choice : choice.substring(0, equals));
                values.add(equals < 0 ? choice : choice.substring(equals + 1));
            }
        }
    }
}
