#include <fcntl.h>
#include <errno.h>
#include <sys/ioctl.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <libdrm/drm.h>
#include <libdrm/drm_mode.h>

#define PROPERTY_NAME "Content Protection"

int main(int argc, char *argv[])
{
	int fd, ret, i, prop_idx;
	uint32_t *connector_id = NULL, *prop_id = NULL;
	uint64_t *prop_value = NULL;
	struct drm_mode_card_res resources;
	struct drm_mode_get_connector connector;
	struct drm_mode_get_property get_prop;
	struct drm_mode_connector_set_property set_prop;

	if (argc != 2 || (argv[1][0] != '0' && argv[1][0] != '1')) {
		printf("Invalid arguments, must specify 1 | 0\n");
		return -1;
	}

	fd = open("/dev/dri/card0", O_RDWR);
	if (fd < 0) {
		printf("Failed to open fd %d\n", errno);
		return errno;
	}

	memset(&resources, 0, sizeof(resources));

	ret = ioctl(fd, DRM_IOCTL_MODE_GETRESOURCES, &resources);
	if (ret) {
		printf("GETRESOURCES(1) failed with %d\n", errno);
		goto out;
	}

	connector_id = malloc(resources.count_connectors * sizeof(uint32_t));

	resources.connector_id_ptr = (uint64_t)(unsigned long)connector_id;
	resources.count_fbs = 0;
	resources.count_crtcs = 0;
	resources.count_encoders = 0;

	ret = ioctl(fd, DRM_IOCTL_MODE_GETRESOURCES, &resources);
	if (ret) {
		printf("GETRESOURCES(2) failed with %d\n", errno);
		goto out;
	}

	for (i = 0; i < resources.count_connectors; i++) {
		memset(&connector, 0, sizeof(connector));
		connector.connector_id = connector_id[i];

		ret = ioctl(fd, DRM_IOCTL_MODE_GETCONNECTOR, &connector);
		if (ret) {
			printf("GETCONNECTOR (%d) failed with %d\n",
					connector_id[i], errno);
			goto out;
		}

		if (connector.connector_type == DRM_MODE_CONNECTOR_HDMIA)
			break;
	}
	if (i == resources.count_connectors) {
		printf("Connector not found\n");
		ret = -EINVAL;
		goto out;
	}

	prop_id = malloc(connector.count_props * sizeof(uint32_t));
	prop_value = malloc(connector.count_props * sizeof(uint64_t));

	connector.count_modes = 0;
	connector.count_encoders = 0;
	connector.props_ptr = (uint64_t)(unsigned long)prop_id;
	connector.prop_values_ptr = (uint64_t)(unsigned long)prop_value;

	ret = ioctl(fd, DRM_IOCTL_MODE_GETCONNECTOR, &connector);
	if (ret) {
		printf("GETCONNECTOR(1) (%d) failed with %d\n",
				connector.connector_id, errno);
		goto out;
	}

	for (i = 0; i < connector.count_props; i++) {
		memset(&get_prop, 0, sizeof(get_prop));
		get_prop.prop_id = prop_id[i];

		ret = ioctl(fd, DRM_IOCTL_MODE_GETPROPERTY, &get_prop);
		if (ret) {
			printf("GETPROPERTY(1) %d failed with %d\n", prop_id[i],
					errno);
			goto out;
		}

		if (!strcmp(PROPERTY_NAME, get_prop.name))
			break;
	}
	if (i == connector.count_props) {
		printf("Property not found");
		ret = -EINVAL;
		goto out;
	}
	prop_idx = i;

	set_prop.value = argv[1][0] - '0';
	set_prop.prop_id = prop_id[prop_idx];
	set_prop.connector_id = connector.connector_id;

	ret = ioctl(fd, DRM_IOCTL_MODE_SETPROPERTY, &set_prop);
	if (ret) {
		printf("Set property failed with %d\n", errno);
		goto out;
	}

	for (i = 0; i < 100; i++) {
		connector.count_modes = 0;
		connector.count_encoders = 0;
		ret = ioctl(fd, DRM_IOCTL_MODE_GETCONNECTOR, &connector);
		if (ret) {
			printf("GETCONNECTOR(2) (%d) failed with %d\n",
					connector_id[prop_idx], errno);
			goto out;
		}

		if (set_prop.value) {
			if (prop_value[prop_idx] == 2) {
				printf("Content protection is enabled!\n");
				break;
			}
		} else {
			if (prop_value[prop_idx] == 0) {
				printf("Content protection is off!\n");
				break;
			}
		}
		printf("Content protection returned %lld\n",
				prop_value[prop_idx]);
		usleep(100 * 1000);
	}

out:
	free(prop_value);
	free(prop_id);
	free(connector_id);
	close(fd);
	return ret;
}
