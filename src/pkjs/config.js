module.exports = [
  { "type": "heading", "defaultValue": "Plunk" },
  {
    "type": "section",
    "items": [
      {
        "type": "toggle", "messageKey": "Minute", "defaultValue": true,
        "label": "Minute on the pebble",
        "description": "When off, the pebble is small and blank. Flick your wrist to see the minute."
      },
      { "type": "toggle", "messageKey": "Date", "defaultValue": true, "label": "Date" },
      {
        "type": "toggle", "messageKey": "Steps", "defaultValue": true,
        "label": "Steps",
        "description": "The white stone's rim fills clockwise as you near your goal."
      },
      {
        "type": "slider", "messageKey": "Goal", "defaultValue": 10000,
        "label": "Step goal", "min": 2000, "max": 20000, "step": 500
      },
      { "type": "toggle", "messageKey": "Dark", "defaultValue": false, "label": "Dark background" }
    ]
  },
  { "type": "submit", "defaultValue": "Save" }
];
