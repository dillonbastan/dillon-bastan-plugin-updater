# Dillon Bastan Plugin Updater

`resources/helper-revision.txt` is shared by all products. Increase it whenever the installed helper or its service configuration changes. Product installers preserve a newer helper and keep product version registrations separate.

`tests/service-smoke.py <service executable>` checks recovery from an incomplete request and shutdown during a stalled connection. Run it only on an isolated Windows or Linux build runner; it starts the update service.
